#pragma once

#include <HeapGuard.h>
#include <InflateReader.h>
#include <Memory.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>

#include "PngLineConversion.h"
#include "PngRowExpansion.h"

// ============================================================================
// Low-memory streaming PNG decoder backed by InflateReader (uzlib).
//
// Why this exists alongside PNGdec:
//   PNGdec embeds its 32 KB zlib dictionary, inflate state, 15.8 KB scanline
//   buffer, palette, and file buffer into one monolithic 58,912-byte struct.
//   Inside EpubReader the largest free contiguous heap block is ~31.7 KB
//   because Epub reserves InflateReader's 32 KB shared window up-front, so
//   PNGdec cannot even be instantiated for any in-book PNG.
//
// How this fits in ~3-10 KB contiguous inside EpubReader:
//   1. Non-interlaced PNGs are decoded scanline-by-scanline using
//      InflateReader::init(true), which borrows the already-reserved 32 KB
//      shared window (0 B extra window allocation inside EpubReader, or a
//      single 32 KB allocation released on cleanup for one-shot callers).
//   2. Only two scanline buffers (current + previous, each rawRowBytes + 1)
//      and one grayscale line buffer (srcWidth) are allocated as separate
//      small blocks (~3.2 KB largest block for an 800x600 RGBA PNG).
//   3. Downscaled source rows that do not map to any output row are defiltered
//      (to maintain PNG filter state) and skip grayscale/dither/blit work.
//
// Host-testable: depends only on InflateReader, HeapGuard, Memory, and the
// pure pngrow helpers — no PNGdec, GfxRenderer, or HalStorage dependency.
// ============================================================================
namespace pngstream {

constexpr uint32_t kMaxPngDimension = 8192;
constexpr size_t kMaxRawRowBytes = 16384;
constexpr size_t kInflateWindowBytes = 32 * 1024;
constexpr size_t kStreamHeadroomBytes = 16 * 1024;
constexpr size_t kReadBufBytes = 1024;

struct ByteSource {
  void* ctx{nullptr};
  int32_t (*read)(void* ctx, uint8_t* dst, size_t len){nullptr};
  bool (*skip)(void* ctx, size_t delta){nullptr};
};

struct PngHeader {
  uint32_t width{0};
  uint32_t height{0};
  uint8_t bitDepth{0};
  uint8_t colorType{0};
  uint8_t compression{0};
  uint8_t filter{0};
  uint8_t interlace{0};
};

struct StreamBudget {
  size_t rawRowBytes{0};
  size_t filterBpp{0};
  size_t contextBytes{0};
  size_t paletteBytes{0};
  size_t grayLineBytes{0};
  size_t windowBytes{0};
  size_t largestSingleBlock{0};
  size_t totalBytes{0};
  bool valid{false};

  bool fits(size_t freeBytes, size_t largestBlockBytes, size_t headroom = kStreamHeadroomBytes) const {
    if (!valid) return false;
    if (largestSingleBlock > largestBlockBytes) return false;
    if (totalBytes > freeBytes || freeBytes - totalBytes < headroom) return false;
    return true;
  }
};

enum class DecodeError : uint8_t {
  None = 0,
  BadHeader,
  UnsupportedFormat,
  Interlaced,
  LowHeap,
  OutOfMemory,
  CorruptStream,
  Aborted,
};

struct StreamDecodeResult {
  bool ok{false};
  DecodeError error{DecodeError::None};
  PngHeader header{};
  StreamBudget budget{};
  bool usedExistingSharedWindow{false};
};

namespace detail {

inline uint32_t readBe32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

inline uint16_t readBe16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

inline bool readExact(ByteSource& src, uint8_t* dst, size_t len) {
  size_t total = 0;
  while (total < len) {
    const int32_t n = src.read(src.ctx, dst + total, len - total);
    if (n <= 0) return false;
    total += static_cast<size_t>(n);
  }
  return true;
}

inline int channelsForColorType(uint8_t colorType) {
  switch (colorType) {
    case pngrow::kColorGrayscale:
    case pngrow::kColorIndexed:
      return 1;
    case pngrow::kColorTruecolor:
      return 3;
    case pngrow::kColorGrayAlpha:
      return 2;
    case pngrow::kColorTruecolorAlpha:
      return 4;
    default:
      return 0;
  }
}

inline bool isValidColorAndDepth(uint8_t colorType, uint8_t bitDepth) {
  switch (colorType) {
    case pngrow::kColorGrayscale:
      return bitDepth == 1 || bitDepth == 2 || bitDepth == 4 || bitDepth == 8 || bitDepth == 16;
    case pngrow::kColorTruecolor:
    case pngrow::kColorGrayAlpha:
    case pngrow::kColorTruecolorAlpha:
      return bitDepth == 8 || bitDepth == 16;
    case pngrow::kColorIndexed:
      return bitDepth == 1 || bitDepth == 2 || bitDepth == 4 || bitDepth == 8;
    default:
      return false;
  }
}

inline uint8_t paethPredictor(uint8_t a, uint8_t b, uint8_t c) {
  const int p = static_cast<int>(a) + static_cast<int>(b) - static_cast<int>(c);
  const int pa = p > static_cast<int>(a) ? p - static_cast<int>(a) : static_cast<int>(a) - p;
  const int pb = p > static_cast<int>(b) ? p - static_cast<int>(b) : static_cast<int>(b) - p;
  const int pc = p > static_cast<int>(c) ? p - static_cast<int>(c) : static_cast<int>(c) - p;
  if (pa <= pb && pa <= pc) return a;
  if (pb <= pc) return b;
  return c;
}

// uzlib callback context: InflateReader MUST remain the first member so
// reinterpret_cast<StreamInflateCtx*>(uzlib_uncomp*) is well-defined.
struct StreamInflateCtx {
  InflateReader reader;
  ByteSource* src{nullptr};
  uint32_t chunkBytesRemaining{0};
  bool idatFinished{false};
  uint8_t readBuf[kReadBufBytes]{};
};

static_assert(std::is_standard_layout<StreamInflateCtx>::value,
              "StreamInflateCtx must be standard-layout for uzlib callback cast");

inline bool findNextIdat(ByteSource& src, uint32_t& outChunkLen) {
  uint8_t hdr[8];
  while (readExact(src, hdr, 8)) {
    const uint32_t len = readBe32(hdr);
    if (std::memcmp(hdr + 4, "IDAT", 4) == 0) {
      if (len == 0) {
        if (!src.skip(src.ctx, 4)) return false;
        continue;
      }
      outChunkLen = len;
      return true;
    }
    if (std::memcmp(hdr + 4, "IEND", 4) == 0) {
      return false;
    }
    if (!src.skip(src.ctx, static_cast<size_t>(len) + 4u)) {
      return false;
    }
  }
  return false;
}

inline int idatReadCallback(uzlib_uncomp* u) {
  auto* ctx = reinterpret_cast<StreamInflateCtx*>(u);
  if (ctx->idatFinished || !ctx->src) return -1;

  while (ctx->chunkBytesRemaining == 0) {
    if (!ctx->src->skip(ctx->src->ctx, 4)) {
      ctx->idatFinished = true;
      return -1;
    }
    if (!findNextIdat(*ctx->src, ctx->chunkBytesRemaining)) {
      ctx->idatFinished = true;
      return -1;
    }
  }

  size_t toRead = sizeof(ctx->readBuf);
  if (toRead > ctx->chunkBytesRemaining) {
    toRead = ctx->chunkBytesRemaining;
  }
  const int32_t n = ctx->src->read(ctx->src->ctx, ctx->readBuf, toRead);
  if (n <= 0) {
    ctx->idatFinished = true;
    return -1;
  }
  ctx->chunkBytesRemaining -= static_cast<uint32_t>(n);
  u->source = ctx->readBuf + 1;
  u->source_limit = ctx->readBuf + n;
  return ctx->readBuf[0];
}

struct TrnsColorKey {
  bool active{false};
  uint16_t gray{0};
  uint16_t r{0};
  uint16_t g{0};
  uint16_t b{0};
};

inline void convert16BitRowToGray(const uint8_t* raw, uint8_t* grayLine, int width, uint8_t colorType,
                                  const TrnsColorKey& trns) {
  switch (colorType) {
    case pngrow::kColorGrayscale:
      for (int x = 0; x < width; ++x) {
        const uint16_t sample16 = readBe16(raw + static_cast<size_t>(x) * 2u);
        grayLine[x] = (trns.active && sample16 == trns.gray) ? 255 : static_cast<uint8_t>(sample16 >> 8);
      }
      break;
    case pngrow::kColorTruecolor:
      for (int x = 0; x < width; ++x) {
        const uint8_t* p = raw + static_cast<size_t>(x) * 6u;
        const uint16_t r16 = readBe16(p);
        const uint16_t g16 = readBe16(p + 2);
        const uint16_t b16 = readBe16(p + 4);
        if (trns.active && r16 == trns.r && g16 == trns.g && b16 == trns.b) {
          grayLine[x] = 255;
        } else {
          const uint8_t r = static_cast<uint8_t>(r16 >> 8);
          const uint8_t g = static_cast<uint8_t>(g16 >> 8);
          const uint8_t b = static_cast<uint8_t>(b16 >> 8);
          grayLine[x] = static_cast<uint8_t>((r * 77 + g * 150 + b * 29) >> 8);
        }
      }
      break;
    case pngrow::kColorGrayAlpha:
      for (int x = 0; x < width; ++x) {
        const uint8_t* p = raw + static_cast<size_t>(x) * 4u;
        const uint8_t gray = p[0];
        const uint8_t alpha = p[2];
        grayLine[x] = static_cast<uint8_t>((gray * alpha + 255 * (255 - alpha)) / 255);
      }
      break;
    case pngrow::kColorTruecolorAlpha:
      for (int x = 0; x < width; ++x) {
        const uint8_t* p = raw + static_cast<size_t>(x) * 8u;
        const uint8_t r = p[0];
        const uint8_t g = p[2];
        const uint8_t b = p[4];
        const uint8_t alpha = p[6];
        const uint8_t gray = static_cast<uint8_t>((r * 77 + g * 150 + b * 29) >> 8);
        grayLine[x] = static_cast<uint8_t>((gray * alpha + 255 * (255 - alpha)) / 255);
      }
      break;
    default:
      std::memset(grayLine, 255, static_cast<size_t>(width));
      break;
  }
}

inline void convertDecodedRowToGray(const uint8_t* raw, uint8_t* grayLine, int width, uint8_t colorType,
                                    uint8_t bitDepth, const uint8_t* palette, bool paletteHasAlpha,
                                    const TrnsColorKey& trns) {
  if (bitDepth == 16) {
    convert16BitRowToGray(raw, grayLine, width, colorType, trns);
    return;
  }

  pngrow::convertLineToGray(raw, grayLine, width, colorType, bitDepth, palette, paletteHasAlpha ? 1 : 0);

  if (!trns.active) return;

  if (colorType == pngrow::kColorGrayscale) {
    for (int x = 0; x < width; ++x) {
      if (pngrow::readPackedSample(raw, x, bitDepth) == trns.gray) {
        grayLine[x] = 255;
      }
    }
  } else if (colorType == pngrow::kColorTruecolor) {
    for (int x = 0; x < width; ++x) {
      const uint8_t* p = raw + static_cast<size_t>(x) * 3u;
      if (p[0] == trns.r && p[1] == trns.g && p[2] == trns.b) {
        grayLine[x] = 255;
      }
    }
  }
}

}  // namespace detail

// Probe PNG signature + IHDR chunk using 33 stack bytes (zero heap).
// Leaves `src` positioned immediately after the IHDR chunk (ready to walk chunks).
inline bool probePngHeader(ByteSource& src, PngHeader& out) {
  static constexpr uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  uint8_t sig[8];
  if (!detail::readExact(src, sig, 8) || std::memcmp(sig, kSig, 8) != 0) {
    return false;
  }

  uint8_t chunkHdr[8];
  if (!detail::readExact(src, chunkHdr, 8)) return false;
  if (detail::readBe32(chunkHdr) != 13 || std::memcmp(chunkHdr + 4, "IHDR", 4) != 0) {
    return false;
  }

  uint8_t ihdr[13];
  if (!detail::readExact(src, ihdr, 13)) return false;
  if (!src.skip(src.ctx, 4)) return false;  // CRC

  out.width = detail::readBe32(ihdr);
  out.height = detail::readBe32(ihdr + 4);
  out.bitDepth = ihdr[8];
  out.colorType = ihdr[9];
  out.compression = ihdr[10];
  out.filter = ihdr[11];
  out.interlace = ihdr[12];

  if (out.width == 0 || out.height == 0 || out.width > kMaxPngDimension || out.height > kMaxPngDimension) {
    return false;
  }
  if (out.compression != 0 || out.filter != 0 || (out.interlace != 0 && out.interlace != 1)) {
    return false;
  }
  return detail::isValidColorAndDepth(out.colorType, out.bitDepth);
}

inline StreamBudget computeStreamBudget(const PngHeader& hdr, bool sharedWindowAlreadyAllocated) {
  StreamBudget b{};
  const int channels = detail::channelsForColorType(hdr.colorType);
  if (channels <= 0 || hdr.width == 0 || hdr.height == 0 ||
      !detail::isValidColorAndDepth(hdr.colorType, hdr.bitDepth)) {
    return b;
  }
  const uint64_t bitsPerPixel = static_cast<uint64_t>(channels) * hdr.bitDepth;
  const uint64_t rawRow = (static_cast<uint64_t>(hdr.width) * bitsPerPixel + 7u) / 8u;
  if (rawRow == 0 || rawRow > kMaxRawRowBytes || hdr.width > kMaxRawRowBytes) {
    return b;
  }

  b.rawRowBytes = static_cast<size_t>(rawRow);
  b.filterBpp = static_cast<size_t>(std::max<uint64_t>(1u, (bitsPerPixel + 7u) / 8u));
  b.contextBytes = sizeof(detail::StreamInflateCtx);
  b.paletteBytes = (hdr.colorType == pngrow::kColorIndexed) ? 1024u : 0u;
  b.grayLineBytes = static_cast<size_t>(hdr.width);
  b.windowBytes = sharedWindowAlreadyAllocated ? 0u : kInflateWindowBytes;

  b.largestSingleBlock = std::max({b.contextBytes, b.rawRowBytes + 1u, b.grayLineBytes, b.paletteBytes, b.windowBytes});
  b.totalBytes = b.contextBytes + (b.rawRowBytes + 1u) * 2u + b.grayLineBytes + b.paletteBytes + b.windowBytes;
  b.valid = true;
  return b;
}

inline bool unfilterPngScanline(uint8_t filterType, uint8_t* cur, const uint8_t* prev, size_t rowBytes, size_t bpp) {
  switch (filterType) {
    case 0:  // None
      return true;
    case 1:  // Sub
      for (size_t i = bpp; i < rowBytes; ++i) {
        cur[i] = static_cast<uint8_t>(cur[i] + cur[i - bpp]);
      }
      return true;
    case 2:  // Up
      for (size_t i = 0; i < rowBytes; ++i) {
        cur[i] = static_cast<uint8_t>(cur[i] + prev[i]);
      }
      return true;
    case 3:  // Average
      for (size_t i = 0; i < rowBytes; ++i) {
        const uint8_t a = (i >= bpp) ? cur[i - bpp] : 0;
        const uint8_t b = prev[i];
        cur[i] = static_cast<uint8_t>(cur[i] + ((static_cast<unsigned>(a) + static_cast<unsigned>(b)) >> 1));
      }
      return true;
    case 4:  // Paeth
      for (size_t i = 0; i < rowBytes; ++i) {
        const uint8_t a = (i >= bpp) ? cur[i - bpp] : 0;
        const uint8_t b = prev[i];
        const uint8_t c = (i >= bpp) ? prev[i - bpp] : 0;
        cur[i] = static_cast<uint8_t>(cur[i] + detail::paethPredictor(a, b, c));
      }
      return true;
    default:
      return false;
  }
}

// Stream-decode a non-interlaced PNG from `src`, emitting grayscale rows only
// for source scanlines that map to at least one row in [0, dstHeight).
//
// `onRow(int srcY, int firstDstY, int endDstY, const uint8_t* grayRow)` returns
// true to continue or false to abort early.
// `onYield()` is invoked periodically (every 32 rows) for watchdog cooperation.
template <typename RowCallback, typename YieldCallback>
StreamDecodeResult decodePngStream(ByteSource& src, int dstHeight, RowCallback&& onRow, YieldCallback&& onYield,
                                   const PngHeader* preprobedHeader = nullptr) {
  StreamDecodeResult res{};
  if (dstHeight <= 0) {
    res.error = DecodeError::BadHeader;
    return res;
  }

  if (preprobedHeader) {
    res.header = *preprobedHeader;
  } else if (!probePngHeader(src, res.header)) {
    res.error = DecodeError::BadHeader;
    return res;
  }

  if (res.header.interlace != 0) {
    res.error = DecodeError::Interlaced;
    return res;
  }

  const bool hadSharedWindow = InflateReader::hasSharedWindow();
  res.usedExistingSharedWindow = hadSharedWindow;
  res.budget = computeStreamBudget(res.header, hadSharedWindow);
  if (!res.budget.valid) {
    res.error = DecodeError::UnsupportedFormat;
    return res;
  }
  if (!res.budget.fits(heapguard::freeBytes(), heapguard::largestBlock())) {
    res.error = DecodeError::LowHeap;
    return res;
  }

  // Walk pre-IDAT chunks (PLTE, tRNS, ancillary) until the first non-empty IDAT.
  std::unique_ptr<uint8_t[]> palette;
  bool paletteHasAlpha = false;
  detail::TrnsColorKey trns{};
  uint32_t firstIdatLen = 0;
  bool foundIdat = false;

  uint8_t chunkHdr[8];
  while (detail::readExact(src, chunkHdr, 8)) {
    const uint32_t len = detail::readBe32(chunkHdr);
    if (std::memcmp(chunkHdr + 4, "PLTE", 4) == 0) {
      if (res.header.colorType == pngrow::kColorIndexed) {
        if (len == 0 || len > 768 || (len % 3) != 0) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
        palette = makeUniqueNoThrow<uint8_t[]>(1024);
        if (!palette) {
          res.error = DecodeError::OutOfMemory;
          return res;
        }
        uint8_t* const paletteData = palette.get();
        std::memset(paletteData, 0, 768);
        std::memset(paletteData + 768, 0xFF, 256);
        if (!detail::readExact(src, paletteData, len) || !src.skip(src.ctx, 4)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
      } else {
        if (!src.skip(src.ctx, static_cast<size_t>(len) + 4u)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
      }
    } else if (std::memcmp(chunkHdr + 4, "tRNS", 4) == 0) {
      if (res.header.colorType == pngrow::kColorIndexed) {
        if (!palette) {
          palette = makeUniqueNoThrow<uint8_t[]>(1024);
          if (!palette) {
            res.error = DecodeError::OutOfMemory;
            return res;
          }
          uint8_t* const paletteInit = palette.get();
          std::memset(paletteInit, 0, 768);
          std::memset(paletteInit + 768, 0xFF, 256);
        }
        uint8_t* const paletteData = palette.get();
        const size_t alphaLen = std::min<size_t>(len, 256u);
        if (alphaLen > 0 && !detail::readExact(src, paletteData + 768, alphaLen)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
        const size_t skipTail = (len - alphaLen) + 4u;
        if (!src.skip(src.ctx, skipTail)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
        paletteHasAlpha = alphaLen > 0;
      } else if (res.header.colorType == pngrow::kColorGrayscale && len == 2) {
        uint8_t buf[2];
        if (!detail::readExact(src, buf, 2) || !src.skip(src.ctx, 4)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
        trns.active = true;
        trns.gray = detail::readBe16(buf);
      } else if (res.header.colorType == pngrow::kColorTruecolor && len == 6) {
        uint8_t buf[6];
        if (!detail::readExact(src, buf, 6) || !src.skip(src.ctx, 4)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
        trns.active = true;
        trns.r = detail::readBe16(buf);
        trns.g = detail::readBe16(buf + 2);
        trns.b = detail::readBe16(buf + 4);
      } else {
        if (!src.skip(src.ctx, static_cast<size_t>(len) + 4u)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
      }
    } else if (std::memcmp(chunkHdr + 4, "IDAT", 4) == 0) {
      if (len == 0) {
        if (!src.skip(src.ctx, 4)) {
          res.error = DecodeError::CorruptStream;
          return res;
        }
        continue;
      }
      firstIdatLen = len;
      foundIdat = true;
      break;
    } else if (std::memcmp(chunkHdr + 4, "IEND", 4) == 0) {
      break;
    } else {
      if (!src.skip(src.ctx, static_cast<size_t>(len) + 4u)) {
        res.error = DecodeError::CorruptStream;
        return res;
      }
    }
  }

  if (!foundIdat) {
    res.error = DecodeError::CorruptStream;
    return res;
  }

  // Allocate inflate context and scanline buffers as separate small blocks.
  std::unique_ptr<detail::StreamInflateCtx> infCtx(new (std::nothrow) detail::StreamInflateCtx());
  auto curRowBuf = makeUniqueNoThrow<uint8_t[]>(res.budget.rawRowBytes + 1u);
  auto prevRowBuf = makeUniqueNoThrow<uint8_t[]>(res.budget.rawRowBytes + 1u);
  auto grayLineBuf = makeUniqueNoThrow<uint8_t[]>(res.budget.grayLineBytes);
  if (!infCtx || !curRowBuf || !prevRowBuf || !grayLineBuf) {
    res.error = DecodeError::OutOfMemory;
    return res;
  }
  std::memset(prevRowBuf.get(), 0, res.budget.rawRowBytes + 1u);

  const ScopedCleanup releaseWindowIfTemporary{[&infCtx, hadSharedWindow]() {
    if (infCtx) {
      infCtx->reader.deinit();
    }
    if (!hadSharedWindow) {
      InflateReader::releaseSharedWindow();
    }
  }};

  infCtx->src = &src;
  infCtx->chunkBytesRemaining = firstIdatLen;
  infCtx->idatFinished = false;
  if (!infCtx->reader.init(true)) {
    res.error = DecodeError::OutOfMemory;
    return res;
  }
  infCtx->reader.setReadCallback(detail::idatReadCallback);

  // Validate 2-byte RFC 1950 zlib header before inflating scanlines.
  const uint8_t cmf = uzlib_get_byte(infCtx->reader.raw());
  const uint8_t flg = uzlib_get_byte(infCtx->reader.raw());
  if (infCtx->reader.raw()->eof || (cmf & 0x0Fu) != 8u || (cmf >> 4) > 7u ||
      ((static_cast<unsigned>(cmf) * 256u + flg) % 31u) != 0u || (flg & 0x20u) != 0u) {
    res.error = DecodeError::CorruptStream;
    return res;
  }

  const int srcWidth = static_cast<int>(res.header.width);
  const int srcHeight = static_cast<int>(res.header.height);
  const size_t rowWithFilter = res.budget.rawRowBytes + 1u;
  int lastDstY = -1;

  for (int y = 0; y < srcHeight; ++y) {
    if (!infCtx->reader.read(curRowBuf.get(), rowWithFilter) || infCtx->reader.raw()->eof) {
      res.error = DecodeError::CorruptStream;
      return res;
    }

    uint8_t* curPixels = curRowBuf.get() + 1;
    const uint8_t* prevPixels = prevRowBuf.get() + 1;
    if (!unfilterPngScanline(curRowBuf[0], curPixels, prevPixels, res.budget.rawRowBytes, res.budget.filterBpp)) {
      res.error = DecodeError::CorruptStream;
      return res;
    }

    int firstDstY = 0;
    int endDstY = 0;
    pngrow::computeDstRowRange(y, srcHeight, dstHeight, lastDstY, &firstDstY, &endDstY);
    if (firstDstY < endDstY) {
      detail::convertDecodedRowToGray(curPixels, grayLineBuf.get(), srcWidth, res.header.colorType, res.header.bitDepth,
                                      palette.get(), paletteHasAlpha, trns);
      if (!onRow(y, firstDstY, endDstY, grayLineBuf.get())) {
        res.error = DecodeError::Aborted;
        return res;
      }
      lastDstY = endDstY - 1;
    }

    curRowBuf.swap(prevRowBuf);

    if ((y & 31) == 31) {
      onYield();
    }
  }

  res.ok = true;
  res.error = DecodeError::None;
  return res;
}

}  // namespace pngstream
