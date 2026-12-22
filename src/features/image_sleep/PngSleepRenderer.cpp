#include "PngSleepRenderer.h"

#include <FeatureFlags.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <HeapGuard.h>
#include <InflateReader.h>
#include <Logging.h>

#include "core/registries/HeapReclaimRegistry.h"

#if ENABLE_IMAGE_SLEEP
#include <Epub/converters/PngLineConversion.h>
#include <Epub/converters/PngRowExpansion.h>
#include <Epub/converters/PngStreamDecoder.h>
#include <Epub/converters/PngToFramebufferConverter.h>
#include <PNGdec.h>

#include <cstdint>
#include <new>
#include <string>

namespace {

static_assert(PNG_PIXEL_GRAYSCALE == pngrow::kColorGrayscale, "PNG pixel type mismatch");
static_assert(PNG_PIXEL_TRUECOLOR == pngrow::kColorTruecolor, "PNG pixel type mismatch");
static_assert(PNG_PIXEL_INDEXED == pngrow::kColorIndexed, "PNG pixel type mismatch");
static_assert(PNG_PIXEL_GRAY_ALPHA == pngrow::kColorGrayAlpha, "PNG pixel type mismatch");
static_assert(PNG_PIXEL_TRUECOLOR_ALPHA == pngrow::kColorTruecolorAlpha, "PNG pixel type mismatch");

constexpr size_t PNG_DECODER_SIZE = sizeof(PNG);
constexpr size_t PNG_DECODER_MIN_FREE_SIZE = PNG_DECODER_SIZE + 8192;

struct PngOverlayCtx {
  const GfxRenderer* renderer;
  int screenW;
  int screenH;
  int srcWidth;
  int dstWidth;
  int dstX;
  int dstY;
  float yScale;
  int lastDstY;
  int32_t transparentColor;
  int bitsPerSample;
  PNG* pngObj;
};

int32_t pngSleepStreamRead(void* ctx, uint8_t* dst, size_t len) {
  auto* f = static_cast<HalFile*>(ctx);
  if (!f || len == 0) return 0;
  return static_cast<int32_t>(f->read(dst, len));
}

bool pngSleepStreamSkip(void* ctx, size_t delta) {
  auto* f = static_cast<HalFile*>(ctx);
  if (!f) return false;
  if (delta == 0) return true;
  if (delta > 0x7FFFFFFFu) return false;
  return f->seekCur(static_cast<int32_t>(delta));
}

void* pngSleepOpen(const char* filename, int32_t* size) {
  auto* f = new (std::nothrow) HalFile();
  if (!f) {
    LOG_ERR("SLP", "Failed to allocate PNG sleep file handle");
    return nullptr;
  }
  if (!Storage.openFileForRead("SLP", std::string(filename), *f)) {
    delete f;
    return nullptr;
  }
  *size = static_cast<int32_t>(f->size());
  return f;
}

void pngSleepClose(void* handle) {
  auto* f = reinterpret_cast<HalFile*>(handle);
  if (f) {
    f->close();
    delete f;
  }
}

int32_t pngSleepRead(PNGFILE* pFile, uint8_t* pBuf, int32_t len) {
  auto* f = reinterpret_cast<HalFile*>(pFile->fHandle);
  return f ? static_cast<int32_t>(f->read(pBuf, len)) : 0;
}

int32_t pngSleepSeek(PNGFILE* pFile, int32_t pos) {
  auto* f = reinterpret_cast<HalFile*>(pFile->fHandle);
  if (!f) return -1;
  return f->seek(pos) ? pos : -1;
}

int pngOverlayDraw(PNGDRAW* pDraw) {
  auto* ctx = reinterpret_cast<PngOverlayCtx*>(pDraw->pUser);
  if (!ctx) return 0;

  if (ctx->transparentColor == -2) {
    const int pixelType = pDraw->iPixelType;
    ctx->transparentColor = (pDraw->iHasAlpha && (pixelType == PNG_PIXEL_TRUECOLOR || pixelType == PNG_PIXEL_GRAYSCALE))
                                ? static_cast<int32_t>(ctx->pngObj->getTransparentColor())
                                : -1;
  }

  const int destY = ctx->dstY + static_cast<int>(pDraw->y * ctx->yScale);
  if (destY == ctx->lastDstY) return 1;
  ctx->lastDstY = destY;
  if (destY < 0 || destY >= ctx->screenH) return 1;

  pngrow::renderOverlayRow(
      pDraw->pPixels, ctx->srcWidth, ctx->dstWidth, ctx->dstX, ctx->screenW, pDraw->iPixelType, ctx->bitsPerSample,
      pDraw->pPalette, pDraw->iHasAlpha, ctx->transparentColor,
      [ctx, destY](const int outX, const bool isBlack) { ctx->renderer->drawPixel(outX, destY, isBlack); });

  return 1;
}

bool ensurePngDecoderHeap(const GfxRenderer& renderer) {
  if (heapguard::freeBytes() >= PNG_DECODER_MIN_FREE_SIZE && heapguard::largestBlock() >= PNG_DECODER_SIZE) {
    return true;
  }
  // cppcheck-suppress knownConditionTrueFalse
  if (!core::HeapReclaimRegistry::empty()) {
    core::HeapReclaimRegistry::releaseAll();
  }
  if (auto* fontCache = renderer.getFontCacheManager()) {
    fontCache->clearCache();
    fontCache->resetStats();
  }
  InflateReader::releaseSharedWindow();
  return heapguard::freeBytes() >= PNG_DECODER_MIN_FREE_SIZE && heapguard::largestBlock() >= PNG_DECODER_SIZE;
}

}  // namespace

bool PngSleepRenderer::drawTransparentPng(const std::string& path, const GfxRenderer& renderer, const int targetX,
                                          const int targetY, const int targetWidth, const int targetHeight) {
  if (targetWidth <= 0 || targetHeight <= 0) {
    return false;
  }

  pngstream::PngHeader hdr{};
  {
    HalFile probeFile;
    if (!Storage.openFileForRead("SLP", path, probeFile)) {
      return false;
    }
    pngstream::ByteSource src{&probeFile, pngSleepStreamRead, pngSleepStreamSkip};
    const bool probed = pngstream::probePngHeader(src, hdr);
    probeFile.close();
    if (!probed) {
      LOG_ERR("SLP", "Invalid, zero, or over-limit PNG overlay header: %s", path.c_str());
      return false;
    }
  }

  if (hdr.interlace != 0) {
    LOG_ERR("SLP", "Interlaced PNG overlay not supported: %s", path.c_str());
    return false;
  }
  if (hdr.bitDepth == 16 || !pngrow::isSupportedBitDepth(hdr.colorType, hdr.bitDepth)) {
    LOG_ERR("SLP", "Unsupported PNG overlay bit depth %u (colorType=%u): %s", static_cast<unsigned>(hdr.bitDepth),
            static_cast<unsigned>(hdr.colorType), path.c_str());
    return false;
  }
  if (hdr.width > static_cast<uint32_t>(INT16_MAX) || hdr.height > static_cast<uint32_t>(INT16_MAX) ||
      !PngToFramebufferConverter::validateDimensions(static_cast<int>(hdr.width), static_cast<int>(hdr.height),
                                                     "PNG")) {
    LOG_ERR("SLP", "PNG overlay dimensions rejected (%ux%u): %s", static_cast<unsigned>(hdr.width),
            static_cast<unsigned>(hdr.height), path.c_str());
    return false;
  }
#ifdef PNG_MAX_BUFFERED_PIXELS
  const size_t requiredInternal =
      pngrow::requiredPngInternalBufferBytes(static_cast<int>(hdr.width), hdr.colorType, hdr.bitDepth);
  if (requiredInternal > PNG_MAX_BUFFERED_PIXELS) {
    LOG_ERR("SLP", "PNG overlay row buffer too large (%u > %d) for %ux%u: %s", static_cast<unsigned>(requiredInternal),
            PNG_MAX_BUFFERED_PIXELS, static_cast<unsigned>(hdr.width), static_cast<unsigned>(hdr.height), path.c_str());
    return false;
  }
#endif

  if (!ensurePngDecoderHeap(renderer)) {
    return false;
  }

  auto* png = new (std::nothrow) PNG();
  if (!png) {
    LOG_ERR("SLP", "Failed to allocate PNG sleep decoder for %s", path.c_str());
    return false;
  }

  int rc = png->open(path.c_str(), pngSleepOpen, pngSleepClose, pngSleepRead, pngSleepSeek, pngOverlayDraw);
  if (rc != PNG_SUCCESS) {
    LOG_ERR("SLP", "PNG overlay open failed: %s (rc=%d)", path.c_str(), rc);
    png->close();
    delete png;
    return false;
  }

  const int srcW = png->getWidth();
  const int srcH = png->getHeight();
  if (srcW <= 0 || srcH <= 0 || srcW != static_cast<int>(hdr.width) || srcH != static_cast<int>(hdr.height)) {
    LOG_ERR("SLP", "PNG overlay dimensions changed or invalid (%dx%d vs %ux%u): %s", srcW, srcH,
            static_cast<unsigned>(hdr.width), static_cast<unsigned>(hdr.height), path.c_str());
    png->close();
    delete png;
    return false;
  }
  int dstW = srcW;
  int dstH = srcH;
  float yScale = 1.0f;

  if (srcW > targetWidth || srcH > targetHeight) {
    const float scaleX = static_cast<float>(targetWidth) / static_cast<float>(srcW);
    const float scaleY = static_cast<float>(targetHeight) / static_cast<float>(srcH);
    const float scale = (scaleX < scaleY) ? scaleX : scaleY;
    dstW = static_cast<int>(srcW * scale);
    dstH = static_cast<int>(srcH * scale);
    yScale = static_cast<float>(dstH) / static_cast<float>(srcH);
  }
  if (dstW <= 0 || dstH <= 0) {
    LOG_ERR("SLP", "PNG overlay scaled to empty output (%dx%d): %s", dstW, dstH, path.c_str());
    png->close();
    delete png;
    return false;
  }

  PngOverlayCtx ctx{&renderer,
                    renderer.getScreenWidth(),
                    renderer.getScreenHeight(),
                    srcW,
                    dstW,
                    targetX + (targetWidth - dstW) / 2,
                    targetY + (targetHeight - dstH) / 2,
                    yScale,
                    -1,
                    -2,
                    static_cast<int>(hdr.bitDepth),
                    png};

  rc = png->decode(&ctx, 0);
  png->close();
  delete png;
  if (rc != PNG_SUCCESS) {
    LOG_ERR("SLP", "PNG overlay decode failed: %s (%d)", path.c_str(), rc);
  }
  return rc == PNG_SUCCESS;
}

#else

bool PngSleepRenderer::drawTransparentPng(const std::string&, const GfxRenderer&, int, int, int, int) { return false; }

#endif  // ENABLE_IMAGE_SLEEP
