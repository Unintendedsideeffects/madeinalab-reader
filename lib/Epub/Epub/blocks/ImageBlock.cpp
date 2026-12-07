#include "ImageBlock.h"

#include <FontCacheManager.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HardwareSerial.h>
#include <Logging.h>
#include <Serialization.h>

#include <algorithm>

#include "Epub/converters/DirectPixelWriter.h"
#include "Epub/converters/ImageDecoderFactory.h"
#include "SpiBusMutex.h"

// Cache file format:
// - uint16_t width
// - uint16_t height
// - uint8_t pixels[...] - 2 bits per pixel, packed (4 pixels per byte), row-major order

namespace {

// Pages are deserialized afresh on each visit, and the tiled grayscale flow
// re-renders an image page once for the BW pass and again for every band of both
// gray planes (~14 passes). Without a memo, an image that cannot decode is
// re-attempted on every one of those passes. Keep a bounded, allocation-free
// record so it renders its placeholder directly for the rest of the session.
// EpubReaderActivity clears this on entry so transient memory/storage failures
// are retried. Ported from upstream/develop, which already carried this.
constexpr size_t MAX_SESSION_IMAGE_FAILURES = 16;
uint64_t failedImageHashes[MAX_SESSION_IMAGE_FAILURES];
size_t failedImageCount = 0;

uint64_t imagePathHash(const std::string& path) {
  uint64_t hash = 14695981039346656037ull;  // FNV-1a
  for (const char c : path) {
    hash ^= static_cast<uint8_t>(c);
    hash *= 1099511628211ull;
  }
  return hash;
}

bool imageFailedThisSession(const std::string& path) {
  const uint64_t hash = imagePathHash(path);
  for (size_t i = 0; i < failedImageCount; i++) {
    if (failedImageHashes[i] == hash) return true;
  }
  return false;
}

void rememberImageFailure(const std::string& path) {
  if (failedImageCount == MAX_SESSION_IMAGE_FAILURES || imageFailedThisSession(path)) return;
  failedImageHashes[failedImageCount++] = imagePathHash(path);
}

std::string getCachePath(const std::string& imagePath) {
  // Replace the extension with .pxc (pixel cache).
  //
  // The dot must come after the last '/' to count as an extension separator.
  // Extracted images live at "/.crosspoint/epub_<hash>/img_<spine>_<n>" and
  // O'Reilly EPUBs name their sources without an extension, so a bare rfind('.')
  // matched the dot in "/.crosspoint" and truncated the whole path: EVERY such
  // image cached to a single "/.pxc" at the SD root. Figures then overwrote one
  // another and a page could render a bitmap belonging to a different image.
  const size_t dotPos = imagePath.rfind('.');
  const size_t slashPos = imagePath.rfind('/');
  const bool hasExtension = dotPos != std::string::npos && (slashPos == std::string::npos || dotPos > slashPos);
  if (hasExtension) {
    return imagePath.substr(0, dotPos) + ".pxc";
  }
  return imagePath + ".pxc";
}

bool renderFromCache(GfxRenderer& renderer, const std::string& cachePath, int x, int y, int expectedWidth,
                     int expectedHeight) {
  HalFile cacheFile;
  if (!Storage.openFileForRead("IMG", cachePath, cacheFile)) {
    return false;
  }

  uint16_t cachedWidth, cachedHeight;
  if (cacheFile.read(&cachedWidth, 2) != 2 || cacheFile.read(&cachedHeight, 2) != 2) {
    return false;
  }

  // Verify dimensions are close (allow 1 pixel tolerance for rounding differences)
  int widthDiff = abs(cachedWidth - expectedWidth);
  int heightDiff = abs(cachedHeight - expectedHeight);
  if (widthDiff > 1 || heightDiff > 1) {
    LOG_ERR("IMG", "Cache dimension mismatch: %dx%d vs %dx%d", cachedWidth, cachedHeight, expectedWidth,
            expectedHeight);
    return false;
  }

  // Use cached dimensions for rendering (they're the actual decoded size)
  expectedWidth = cachedWidth;
  expectedHeight = cachedHeight;

  LOG_DBG("IMG", "Loading from cache: %s (%dx%d)", cachePath.c_str(), cachedWidth, cachedHeight);

  // Read several rows per SD access. A full-page image is re-rendered on every
  // grayscale strip pass (~14x per page), and a one-row-per-read loop here means
  // cachedHeight (~728) tiny reads through the storage mutex + SdFat each time —
  // the dominant cost of displaying an image page. Batching rows into a ~4KB
  // buffer cuts that to ~20 reads per pass without holding the whole image.
  const int bytesPerRow = (cachedWidth + 3) / 4;  // 2 bits per pixel, 4 pixels per byte
  int rowsPerRead = 4096 / bytesPerRow;
  if (rowsPerRead < 1) rowsPerRead = 1;
  if (rowsPerRead > cachedHeight) rowsPerRead = cachedHeight;
  uint8_t* readBuffer = (uint8_t*)malloc((size_t)rowsPerRead * bytesPerRow);
  if (!readBuffer) {
    // Fall back to a single-row buffer under memory pressure.
    rowsPerRead = 1;
    readBuffer = (uint8_t*)malloc(bytesPerRow);
  }
  if (!readBuffer) {
    LOG_ERR("IMG", "Failed to allocate row buffer");
    return false;
  }

  DirectPixelWriter pw;
  pw.init(renderer);

  int rowsInBuffer = 0;
  int bufferRow = 0;
  for (int row = 0; row < cachedHeight; row++) {
    if (bufferRow >= rowsInBuffer) {
      const int toRead = (cachedHeight - row < rowsPerRead) ? (cachedHeight - row) : rowsPerRead;
      const size_t bytes = (size_t)toRead * bytesPerRow;
      if (cacheFile.read(readBuffer, bytes) != static_cast<int>(bytes)) {
        LOG_ERR("IMG", "Cache read error at row %d", row);
        free(readBuffer);
        return false;
      }
      rowsInBuffer = toRead;
      bufferRow = 0;
    }

    const uint8_t* rowBuffer = readBuffer + (size_t)bufferRow * bytesPerRow;
    bufferRow++;

    const int destY = y + row;
    pw.beginRow(destY);
    // On a grayscale strip pass only a narrow column window of the image is in
    // the active band; skip the rest instead of unpacking+clipping every pixel.
    int colStart, colEnd;
    pw.bandColRange(x, cachedWidth, colStart, colEnd);
    for (int col = colStart; col < colEnd; col++) {
      const int byteIdx = col >> 2;            // col / 4
      const int bitShift = 6 - (col & 3) * 2;  // MSB first within byte
      uint8_t pixelValue = (rowBuffer[byteIdx] >> bitShift) & 0x03;

      pw.writePixel(x + col, pixelValue);
    }
  }

  free(readBuffer);
  LOG_DBG("IMG", "Cache render complete");
  return true;
}

}  // namespace

void ImageBlock::render(GfxRenderer& renderer, const int x, const int y, const int fontId) {
  // The font-prewarm scan pass only accumulates glyphs; an image contributes
  // none, and its DirectPixelWriter output bypasses the renderer's scan-mode
  // suppression, so it would otherwise do a full (discarded) cache render every
  // page view. Skip it here. The image still draws in the real BW/grayscale
  // passes; on first view this just moves the one-time decode to the BW pass.
  FontCacheManager* fcm = renderer.getFontCacheManager();
  if (fcm && fcm->isScanning()) return;

  SpiBusMutex::Guard guard;
  // Tiled grayscale (#2190): skip the whole image when it doesn't touch the
  // active band. The per-pixel writer already clips off-band pixels, but without
  // this each of the ~7 bands per plane re-ran the full cache load / pixel walk
  // and discarded the result — the dominant cost of AA on image pages. The check
  // is orientation-aware and returns true when no strip is active, so the BW
  // pass and non-tiled controllers render the image exactly as before.
  if (!renderer.glyphIntersectsStrip(x, y, x + width - 1, y + height - 1)) {
    return;
  }

  LOG_DBG("IMG", "Rendering image at %d,%d: %s (%dx%d)", x, y, imagePath.c_str(), width, height);

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();

  // Bounds check render position using logical screen dimensions
  if (x < 0 || y < 0 || x + width > screenWidth || y + height > screenHeight) {
    LOG_ERR("IMG", "Invalid render position: (%d,%d) size (%dx%d) screen (%dx%d)", x, y, width, height, screenWidth,
            screenHeight);
    return;
  }

  // An image that already failed this session renders its placeholder straight
  // away: no re-open, no re-probe, no re-decode, and no duplicate error log.
  if (imageFailedThisSession(imagePath)) {
    renderPlaceholder(renderer, x, y, fontId);
    return;
  }

  // Try to render from cache first
  std::string cachePath = getCachePath(imagePath);
  if (renderFromCache(renderer, cachePath, x, y, width, height)) {
    return;  // Successfully rendered from cache
  }

  // No cache - need to decode the image
  // Check if image file exists
  HalFile file;
  if (!Storage.openFileForRead("IMG", imagePath, file)) {
    LOG_ERR("IMG", "Image file not found: %s", imagePath.c_str());
    rememberImageFailure(imagePath);
    renderPlaceholder(renderer, x, y, fontId);
    return;
  }
  size_t fileSize = file.size();
  file.close();

  if (fileSize == 0) {
    LOG_ERR("IMG", "Image file is empty: %s", imagePath.c_str());
    rememberImageFailure(imagePath);
    renderPlaceholder(renderer, x, y, fontId);
    return;
  }

  LOG_DBG("IMG", "Decoding and caching: %s", imagePath.c_str());

  RenderConfig config;
  config.x = x;
  config.y = y;
  config.maxWidth = width;
  config.maxHeight = height;
  config.useGrayscale = true;
  config.useDithering = true;
  config.performanceMode = false;
  config.useExactDimensions = true;  // Use pre-calculated dimensions to avoid rounding mismatches
  config.cachePath = cachePath;      // Enable caching during decode

  ImageToFramebufferDecoder* decoder = ImageDecoderFactory::getDecoder(imagePath);
  if (!decoder) {
    LOG_ERR("IMG", "No decoder found for image: %s", imagePath.c_str());
    rememberImageFailure(imagePath);
    renderPlaceholder(renderer, x, y, fontId);
    return;
  }

  LOG_DBG("IMG", "Using %s decoder", decoder->getFormatName());

  bool success = decoder->decodeToFramebuffer(imagePath, renderer, config);
  if (!success) {
    LOG_ERR("IMG", "Failed to decode image: %s", imagePath.c_str());
    // A decoder writes straight to the framebuffer as it walks the image, so a
    // mid-decode failure leaves partial rows painted on screen. Overwrite the
    // box with a clear labeled placeholder and remember the failure so the
    // remaining render passes for this page skip decoding and do not re-log.
    rememberImageFailure(imagePath);
    renderPlaceholder(renderer, x, y, fontId);
    return;
  }

  LOG_DBG("IMG", "Decode successful");
}

// A hairline border with a white interior and centered alt text (or "Image
// unavailable" when no alt text is present) so a failed decode reads clearly
// instead of looking like an empty box or rendering glitch.
void ImageBlock::renderPlaceholder(GfxRenderer& renderer, const int x, const int y, const int fontId) const {
  renderer.fillRect(x, y, width, height, true);
  if (width > 2 && height > 2) {
    renderer.fillRect(x + 1, y + 1, width - 2, height - 2, false);
  }
  if (fontId < 0) return;

  constexpr int kPadX = 10;
  constexpr int kPadY = 8;
  constexpr int kMaxLines = 3;
  const int innerW = width - kPadX * 2;
  const int innerH = height - kPadY * 2;
  const int lineH = renderer.getLineHeight(fontId);
  if (innerW < 32 || lineH <= 0 || innerH < lineH) {
    return;
  }

  const int maxLines = std::min(kMaxLines, innerH / lineH);
  const std::string label = placeholderLabel(altText);
  std::string lines[kMaxLines];
  int lineCount = 0;

  size_t pos = 0;
  while (pos < label.size() && lineCount < maxLines) {
    while (pos < label.size() && label[pos] == ' ') ++pos;
    if (pos >= label.size()) break;

    if (lineCount == maxLines - 1) {
      lines[lineCount++] = renderer.truncatedText(fontId, label.c_str() + pos, innerW);
      break;
    }

    size_t bestEnd = pos;
    size_t scan = pos;
    while (scan < label.size()) {
      size_t wordEnd = label.find(' ', scan);
      if (wordEnd == std::string::npos) wordEnd = label.size();
      const std::string candidate = label.substr(pos, wordEnd - pos);
      if (renderer.getTextWidth(fontId, candidate.c_str()) <= innerW) {
        bestEnd = wordEnd;
        scan = (wordEnd < label.size()) ? wordEnd + 1 : label.size();
      } else {
        break;
      }
    }

    if (bestEnd > pos) {
      lines[lineCount++] = label.substr(pos, bestEnd - pos);
      pos = bestEnd;
    } else {
      // Single word wider than innerW: truncate and finish cleanly.
      lines[lineCount++] = renderer.truncatedText(fontId, label.c_str() + pos, innerW);
      break;
    }
  }

  if (lineCount == 0) return;
  const int totalTextH = lineCount * lineH;
  const int startY = y + (height - totalTextH) / 2;
  for (int i = 0; i < lineCount; ++i) {
    const int textW = renderer.getTextWidth(fontId, lines[i].c_str());
    const int drawX = x + std::max(kPadX, (width - textW) / 2);
    renderer.drawText(fontId, drawX, startY + i * lineH, lines[i].c_str(), true);
  }
}

void ImageBlock::clearSessionRenderFailures() { failedImageCount = 0; }
