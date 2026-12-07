#include "PngToFramebufferConverter.h"

#include <Arduino.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <HeapGuard.h>
#include <Logging.h>
#include <Memory.h>
#include <PNGdec.h>

#include <cstdlib>
#include <memory>
#include <new>

#include "DirectPixelWriter.h"
#include "DitherUtils.h"
#include "PixelCache.h"
#include "PngLineConversion.h"
#include "PngRowExpansion.h"
#include "PngStreamDecoder.h"

namespace {

// Context struct shared by both the low-memory streaming decoder and the
// interlaced PNGdec fallback.
struct PngContext {
  GfxRenderer* renderer{nullptr};
  const RenderConfig* config{nullptr};
  int screenWidth{0};
  int screenHeight{0};

  // Scaling state
  float scale{1.f};
  int srcWidth{0};
  int srcHeight{0};
  int dstWidth{0};
  int dstHeight{0};
  int lastDstY{-1};  // Track last rendered destination Y to avoid duplicates

  PixelCache cache;
  bool caching{false};

  uint8_t* grayLineBuffer{nullptr};
};

// HalFile adapter for pngstream::ByteSource.
int32_t halFileRead(void* ctx, uint8_t* dst, size_t len) {
  auto* f = static_cast<HalFile*>(ctx);
  if (!f || len == 0) return 0;
  return f->read(dst, len);
}

bool halFileSkip(void* ctx, size_t delta) {
  auto* f = static_cast<HalFile*>(ctx);
  if (!f) return false;
  if (delta == 0) return true;
  if (delta > 0x7FFFFFFFu) return false;
  return f->seekCur(static_cast<int32_t>(delta));
}

// File I/O callbacks for PNGdec (interlaced fallback).
void* pngOpenWithHandle(const char* filename, int32_t* size) {
  HalFile* f = new (std::nothrow) HalFile();
  if (!f) {
    return nullptr;
  }
  if (!Storage.openFileForRead("PNG", std::string(filename), *f)) {
    delete f;
    return nullptr;
  }
  *size = f->size();
  return f;
}

void pngCloseWithHandle(void* handle) {
  HalFile* f = reinterpret_cast<HalFile*>(handle);
  if (f) {
    f->close();
    delete f;
  }
}

int32_t pngReadWithHandle(PNGFILE* pFile, uint8_t* pBuf, int32_t len) {
  HalFile* f = reinterpret_cast<HalFile*>(pFile->fHandle);
  if (!f) return 0;
  return f->read(pBuf, len);
}

int32_t pngSeekWithHandle(PNGFILE* pFile, int32_t pos) {
  HalFile* f = reinterpret_cast<HalFile*>(pFile->fHandle);
  if (!f) return -1;
  return f->seek(pos);
}

// PNGdec embeds its zlib dictionary, inflate state, scanline buffers, palette,
// and file buffer directly in PNG. Used only as fallback for interlaced PNGs.
constexpr size_t PNG_DECODER_ALLOCATION_SIZE = sizeof(PNG);
constexpr size_t PNG_DECODER_HEADROOM = 16 * 1024;

bool hasPngDecoderHeap(const char* operation) {
  if (heapguard::canAllocate(PNG_DECODER_ALLOCATION_SIZE, PNG_DECODER_HEADROOM)) {
    return true;
  }
  LOG_ERR("PNG", "Not enough contiguous heap for PNG %s (free=%u largest=%u need=%u + %u headroom)", operation,
          static_cast<unsigned>(heapguard::freeBytes()), static_cast<unsigned>(heapguard::largestBlock()),
          static_cast<unsigned>(PNG_DECODER_ALLOCATION_SIZE), static_cast<unsigned>(PNG_DECODER_HEADROOM));
  return false;
}

#ifdef SIMULATOR
constexpr int pngDrawBitsPerSample(const PNGDRAW*) { return 8; }
#else
inline int pngDrawBitsPerSample(const PNGDRAW* pDraw) { return pDraw->iBpp; }
#endif

// Emit one expanded grayscale scanline across destination rows [firstDstY, endDstY)
// into the framebuffer and optional 1-row streaming pixel cache.
void blitGrayLineToOutput(PngContext& ctx, const int firstDstY, const int endDstY, const uint8_t* grayLine) {
  const int srcWidth = ctx.srcWidth;
  const int dstWidth = ctx.dstWidth;
  const int outXBase = ctx.config->x;
  const int screenWidth = ctx.screenWidth;
  const bool useDithering = ctx.config->useDithering;

  int dstXStart = 0;
  if (outXBase < 0) {
    dstXStart = -outXBase;
  }
  int dstXEnd = dstWidth;
  if (outXBase + dstWidth > screenWidth) {
    dstXEnd = screenWidth - outXBase;
  }
  if (dstXStart >= dstXEnd) {
    ctx.lastDstY = endDstY - 1;
    return;
  }

  DirectPixelWriter pw;
  pw.init(*ctx.renderer);

  for (int dstY = firstDstY; dstY < endDstY; dstY++) {
    ctx.lastDstY = dstY;
    const int outY = ctx.config->y + dstY;
    if (outY >= ctx.screenHeight) continue;

    pw.beginRow(outY);

    bool caching = ctx.caching;
    DirectCacheWriter cw;
    if (caching) {
      if (!ctx.cache.advanceTo(dstY)) {
        caching = false;
        ctx.caching = false;
      } else {
        cw.init(ctx.cache.buffer, ctx.cache.bytesPerRow, ctx.cache.bandRows, ctx.cache.originX);
        cw.beginRow(outY, ctx.config->y + ctx.cache.bandStart);
      }
    }

    int srcX = 0;
    int error = 0;
    for (int dstX = 0; dstX < dstXStart; dstX++) {
      error += srcWidth;
      while (error >= dstWidth) {
        error -= dstWidth;
        srcX++;
      }
    }

    for (int dstX = dstXStart; dstX < dstXEnd; dstX++) {
      const int outX = outXBase + dstX;
      const uint8_t gray = grayLine[srcX];

      uint8_t ditheredGray;
      if (useDithering) {
        ditheredGray = applyBayerDither4Level(gray, outX, outY);
      } else {
        ditheredGray = gray / 85;
        if (ditheredGray > 3) ditheredGray = 3;
      }

      pw.writePixel(outX, ditheredGray);
      if (caching) cw.writePixel(outX, ditheredGray);

      error += srcWidth;
      while (error >= dstWidth) {
        error -= dstWidth;
        srcX++;
      }
    }
  }
}

void computeOutputDimensions(PngContext& ctx, const RenderConfig& config, const int srcWidth, const int srcHeight) {
  ctx.srcWidth = srcWidth;
  ctx.srcHeight = srcHeight;
  if (config.useExactDimensions && config.maxWidth > 0 && config.maxHeight > 0) {
    ctx.dstWidth = config.maxWidth;
    ctx.dstHeight = config.maxHeight;
    ctx.scale = static_cast<float>(ctx.dstWidth) / ctx.srcWidth;
  } else {
    const float scaleX = static_cast<float>(config.maxWidth) / ctx.srcWidth;
    const float scaleY = static_cast<float>(config.maxHeight) / ctx.srcHeight;
    ctx.scale = (scaleX < scaleY) ? scaleX : scaleY;
    if (ctx.scale > 1.0f) ctx.scale = 1.0f;
    ctx.dstWidth = static_cast<int>(ctx.srcWidth * ctx.scale);
    ctx.dstHeight = static_cast<int>(ctx.srcHeight * ctx.scale);
  }
  ctx.lastDstY = -1;
}

int pngDrawCallback(PNGDRAW* pDraw) {
  auto* ctx = static_cast<PngContext*>(pDraw->pUser);
  if (!ctx || !ctx->renderer || !ctx->config || !ctx->grayLineBuffer) return 0;

  const int srcWidth = pDraw->iWidth;
  const pngrow::LineWriteRange range = pngrow::prepareGrayLine(
      pDraw->y, srcWidth, ctx->srcHeight, ctx->dstHeight, ctx->lastDstY, pDraw->pPixels, pDraw->iPixelType,
      pngDrawBitsPerSample(pDraw), pDraw->pPalette, pDraw->iHasAlpha, ctx->grayLineBuffer);
  if (range.firstDstY >= range.endDstY) return 1;

  blitGrayLineToOutput(*ctx, range.firstDstY, range.endDstY, ctx->grayLineBuffer);
  return 1;
}

bool decodeInterlacedWithPngdec(const std::string& imagePath, GfxRenderer& renderer, const RenderConfig& config,
                                const int expectedWidth, const int expectedHeight) {
  if (!hasPngDecoderHeap("interlaced decode")) {
    return false;
  }

  std::unique_ptr<PNG> png(new (std::nothrow) PNG());
  if (!png) {
    LOG_ERR("PNG", "Failed to allocate PNG decoder");
    return false;
  }

  PngContext ctx;
  ctx.renderer = &renderer;
  ctx.config = &config;
  ctx.screenWidth = renderer.getScreenWidth();
  ctx.screenHeight = renderer.getScreenHeight();

  int rc = png->open(imagePath.c_str(), pngOpenWithHandle, pngCloseWithHandle, pngReadWithHandle, pngSeekWithHandle,
                     pngDrawCallback);
  const ScopedCleanup cleanup{[&png]() { png->close(); }};
  if (rc != PNG_SUCCESS) {
    LOG_ERR("PNG", "Failed to open PNG: %d", rc);
    return false;
  }

  if (png->getWidth() != expectedWidth || png->getHeight() != expectedHeight) {
    LOG_ERR("PNG", "Interlaced PNG dimensions changed between probe and decode");
    return false;
  }

  computeOutputDimensions(ctx, config, png->getWidth(), png->getHeight());

  const int pixelType = png->getPixelType();
  const int bitsPerSample = png->getBpp();
  const size_t requiredInternal = pngrow::requiredPngInternalBufferBytes(ctx.srcWidth, pixelType, bitsPerSample);
  if (requiredInternal > PNG_MAX_BUFFERED_PIXELS) {
    LOG_ERR("PNG",
            "PNG row buffer too small: need %u bytes for width=%d type=%d bpp=%d, configured "
            "PNG_MAX_BUFFERED_PIXELS=%d",
            static_cast<unsigned>(requiredInternal), ctx.srcWidth, pixelType, bitsPerSample, PNG_MAX_BUFFERED_PIXELS);
    return false;
  }

  if (!pngrow::isSupportedBitDepth(pixelType, bitsPerSample)) {
    LOG_ERR("PNG", "Unsupported PNG bit depth %d for type %d", bitsPerSample, pixelType);
    return false;
  }

  constexpr size_t MAX_GRAY_LINE_BUFFER_BYTES = PNG_MAX_BUFFERED_PIXELS / 2;
  const size_t grayBufSize = static_cast<size_t>(ctx.srcWidth);
  if (grayBufSize > MAX_GRAY_LINE_BUFFER_BYTES) {
    LOG_ERR("PNG", "Expanded gray row too wide: need %u bytes for width=%d, max=%u", static_cast<unsigned>(grayBufSize),
            ctx.srcWidth, static_cast<unsigned>(MAX_GRAY_LINE_BUFFER_BYTES));
    return false;
  }
  if (!heapguard::canAllocate(grayBufSize, heapguard::kCriticalFloorBytes)) {
    LOG_ERR("PNG", "Not enough heap for gray line buffer (%u bytes, free=%u)", static_cast<unsigned>(grayBufSize),
            static_cast<unsigned>(heapguard::freeBytes()));
    return false;
  }
  auto grayLineBuffer = makeUniqueNoThrow<uint8_t[]>(grayBufSize);
  if (!grayLineBuffer) {
    LOG_ERR("PNG", "Failed to allocate gray line buffer");
    return false;
  }
  ctx.grayLineBuffer = grayLineBuffer.get();

  ctx.caching = !config.cachePath.empty();
  if (ctx.caching) {
    if (!ctx.cache.begin(config.cachePath, ctx.dstWidth, ctx.dstHeight, config.x, config.y, 1)) {
      LOG_ERR("PNG", "Failed to start cache stream, continuing without caching");
      ctx.caching = false;
    }
  }

  const unsigned long decodeStart = millis();
  rc = png->decode(&ctx, 0);
  const unsigned long decodeTime = millis() - decodeStart;
  ctx.grayLineBuffer = nullptr;

  if (rc != PNG_SUCCESS) {
    LOG_ERR("PNG", "Interlaced PNG decode failed: %d", rc);
    if (ctx.caching) ctx.cache.abort();
    return false;
  }

  LOG_DBG("PNG", "Interlaced PNG decoding complete - render time: %lu ms", decodeTime);
  if (ctx.caching) {
    ctx.cache.finalize();
  }
  return true;
}

}  // namespace

bool PngToFramebufferConverter::getDimensionsStatic(const std::string& imagePath, ImageDimensions& out) {
  HalFile file;
  if (!Storage.openFileForRead("PNG", imagePath, file)) {
    return false;
  }
  const ScopedCleanup closeFile{[&file]() { file.close(); }};

  pngstream::ByteSource src{&file, halFileRead, halFileSkip};
  pngstream::PngHeader hdr{};
  if (!pngstream::probePngHeader(src, hdr)) {
    LOG_ERR("PNG", "Failed to probe PNG header: %s", imagePath.c_str());
    return false;
  }

  if (!validateImageDimensions(static_cast<int>(hdr.width), static_cast<int>(hdr.height), "PNG")) {
    return false;
  }
  out.width = static_cast<int16_t>(hdr.width);
  out.height = static_cast<int16_t>(hdr.height);
  return true;
}

bool PngToFramebufferConverter::decodeToFramebuffer(const std::string& imagePath, GfxRenderer& renderer,
                                                    const RenderConfig& config) {
  LOG_DBG("PNG", "Decoding PNG: %s", imagePath.c_str());

  HalFile file;
  if (!Storage.openFileForRead("PNG", imagePath, file)) {
    LOG_ERR("PNG", "Failed to open PNG file: %s", imagePath.c_str());
    return false;
  }

  pngstream::ByteSource src{&file, halFileRead, halFileSkip};
  pngstream::PngHeader hdr{};
  if (!pngstream::probePngHeader(src, hdr)) {
    file.close();
    LOG_ERR("PNG", "Invalid PNG header: %s", imagePath.c_str());
    return false;
  }

  if (!validateImageDimensions(static_cast<int>(hdr.width), static_cast<int>(hdr.height), "PNG")) {
    file.close();
    return false;
  }

  // Interlaced (Adam7) PNGs require random-pass assembly; fall back to PNGdec
  // only when the heap can accommodate its 59 KB struct.
  if (hdr.interlace != 0) {
    file.close();
    LOG_DBG("PNG", "Interlaced PNG (%ux%u), attempting PNGdec fallback", static_cast<unsigned>(hdr.width),
            static_cast<unsigned>(hdr.height));
    return decodeInterlacedWithPngdec(imagePath, renderer, config, static_cast<int>(hdr.width),
                                      static_cast<int>(hdr.height));
  }

  const ScopedCleanup closeFile{[&file]() { file.close(); }};

  PngContext ctx;
  ctx.renderer = &renderer;
  ctx.config = &config;
  ctx.screenWidth = renderer.getScreenWidth();
  ctx.screenHeight = renderer.getScreenHeight();
  computeOutputDimensions(ctx, config, static_cast<int>(hdr.width), static_cast<int>(hdr.height));

  if (ctx.dstWidth <= 0 || ctx.dstHeight <= 0) {
    LOG_ERR("PNG", "Invalid output dimensions: %dx%d", ctx.dstWidth, ctx.dstHeight);
    return false;
  }

  const bool hasShared = InflateReader::hasSharedWindow();
  const pngstream::StreamBudget budget = pngstream::computeStreamBudget(hdr, hasShared);
  LOG_DBG("PNG", "Stream PNG %dx%d -> %dx%d (type=%u bpp=%u sharedWin=%u maxBlk=%u total=%u free=%u largest=%u)",
          ctx.srcWidth, ctx.srcHeight, ctx.dstWidth, ctx.dstHeight, static_cast<unsigned>(hdr.colorType),
          static_cast<unsigned>(hdr.bitDepth), hasShared ? 1u : 0u, static_cast<unsigned>(budget.largestSingleBlock),
          static_cast<unsigned>(budget.totalBytes), static_cast<unsigned>(heapguard::freeBytes()),
          static_cast<unsigned>(heapguard::largestBlock()));

  if (!budget.fits(heapguard::freeBytes(), heapguard::largestBlock())) {
    LOG_ERR("PNG", "Not enough heap for streaming PNG decode (free=%u largest=%u needMaxBlk=%u needTotal=%u + %u)",
            static_cast<unsigned>(heapguard::freeBytes()), static_cast<unsigned>(heapguard::largestBlock()),
            static_cast<unsigned>(budget.largestSingleBlock), static_cast<unsigned>(budget.totalBytes),
            static_cast<unsigned>(pngstream::kStreamHeadroomBytes));
    return false;
  }

  ctx.caching = !config.cachePath.empty();
  if (ctx.caching) {
    if (!ctx.cache.begin(config.cachePath, ctx.dstWidth, ctx.dstHeight, config.x, config.y, 1)) {
      LOG_ERR("PNG", "Failed to start cache stream, continuing without caching");
      ctx.caching = false;
    }
  }

  const unsigned long decodeStart = millis();
  const pngstream::StreamDecodeResult res = pngstream::decodePngStream(
      src, ctx.dstHeight,
      [&ctx](int /*srcY*/, int firstDstY, int endDstY, const uint8_t* grayRow) {
        blitGrayLineToOutput(ctx, firstDstY, endDstY, grayRow);
        return true;
      },
      []() { yield(); }, &hdr);
  const unsigned long decodeTime = millis() - decodeStart;

  if (!res.ok) {
    LOG_ERR("PNG", "Streaming PNG decode failed (err=%u) for %s", static_cast<unsigned>(res.error), imagePath.c_str());
    if (ctx.caching) ctx.cache.abort();
    return false;
  }

  LOG_DBG("PNG", "Streaming PNG decode complete - render time: %lu ms", decodeTime);
  if (ctx.caching) {
    ctx.cache.finalize();
  }
  return true;
}

bool PngToFramebufferConverter::supportsFormat(const std::string& extension) {
  return FsHelpers::hasPngExtension(extension);
}
