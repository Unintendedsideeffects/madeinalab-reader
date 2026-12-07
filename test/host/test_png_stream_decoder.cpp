#include <Arduino.h>
#include <InflateReader.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "Epub/converters/PngStreamDecoder.h"
#include "doctest/doctest.h"

namespace {

struct VecSource {
  const std::vector<uint8_t>* data{nullptr};
  size_t pos{0};

  static int32_t read(void* ctx, uint8_t* dst, size_t len) {
    auto* s = static_cast<VecSource*>(ctx);
    if (!s || !s->data || s->pos >= s->data->size()) return 0;
    const size_t avail = s->data->size() - s->pos;
    const size_t n = std::min(avail, len);
    std::memcpy(dst, s->data->data() + s->pos, n);
    s->pos += n;
    return static_cast<int32_t>(n);
  }

  static bool skip(void* ctx, size_t delta) {
    auto* s = static_cast<VecSource*>(ctx);
    if (!s || !s->data || delta > s->data->size() - s->pos) return false;
    s->pos += delta;
    return true;
  }

  pngstream::ByteSource asByteSource() { return pngstream::ByteSource{this, read, skip}; }
};

void appendBe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void appendChunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& payload) {
  appendBe32(out, static_cast<uint32_t>(payload.size()));
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), payload.begin(), payload.end());
  appendBe32(out, 0);  // CRC is skipped by streaming decoder
}

// Wrap raw scanline bytes in a valid RFC 1950 zlib stream using stored DEFLATE
// blocks (handles arbitrary sizes, exercising full 32 KB ring-buffer wraparound).
std::vector<uint8_t> zlibWrapStored(const std::vector<uint8_t>& raw) {
  std::vector<uint8_t> z;
  z.push_back(0x78);  // CMF: deflate, 32 KB window
  z.push_back(0x01);  // FLG: FCHECK valid, no FDICT

  uint32_t s1 = 1;
  uint32_t s2 = 0;
  for (uint8_t b : raw) {
    s1 = (s1 + b) % 65521u;
    s2 = (s2 + s1) % 65521u;
  }

  size_t off = 0;
  do {
    const size_t chunk = std::min<size_t>(65535u, raw.size() - off);
    const bool finalBlock = (off + chunk == raw.size());
    z.push_back(finalBlock ? 0x01 : 0x00);
    const uint16_t len = static_cast<uint16_t>(chunk);
    const uint16_t nlen = static_cast<uint16_t>(~len);
    z.push_back(static_cast<uint8_t>(len & 0xFF));
    z.push_back(static_cast<uint8_t>(len >> 8));
    z.push_back(static_cast<uint8_t>(nlen & 0xFF));
    z.push_back(static_cast<uint8_t>(nlen >> 8));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(off),
             raw.begin() + static_cast<std::ptrdiff_t>(off + chunk));
    off += chunk;
  } while (off < raw.size());

  appendBe32(z, (s2 << 16) | s1);
  return z;
}

std::vector<uint8_t> buildPng(uint32_t width, uint32_t height, uint8_t bitDepth, uint8_t colorType,
                              const std::vector<uint8_t>& rawScanlines, uint8_t interlace = 0,
                              const std::vector<uint8_t>& plte = {}, const std::vector<uint8_t>& trns = {},
                              size_t maxIdatChunkSize = 0) {
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

  std::vector<uint8_t> ihdr;
  appendBe32(ihdr, width);
  appendBe32(ihdr, height);
  ihdr.push_back(bitDepth);
  ihdr.push_back(colorType);
  ihdr.push_back(0);  // compression
  ihdr.push_back(0);  // filter
  ihdr.push_back(interlace);
  appendChunk(png, "IHDR", ihdr);

  if (!plte.empty()) {
    appendChunk(png, "PLTE", plte);
  }
  if (!trns.empty()) {
    appendChunk(png, "tRNS", trns);
  }

  const std::vector<uint8_t> zlibData = zlibWrapStored(rawScanlines);
  if (maxIdatChunkSize == 0) {
    appendChunk(png, "IDAT", zlibData);
  } else {
    size_t pos = 0;
    while (pos < zlibData.size()) {
      const size_t n = std::min(maxIdatChunkSize, zlibData.size() - pos);
      std::vector<uint8_t> slice(zlibData.begin() + static_cast<std::ptrdiff_t>(pos),
                                 zlibData.begin() + static_cast<std::ptrdiff_t>(pos + n));
      appendChunk(png, "IDAT", slice);
      // Interleave a benign ancillary chunk to verify chunk skipping between IDATs.
      appendChunk(png, "tEXt", {'k', 0, 'v'});
      pos += n;
    }
  }

  appendChunk(png, "IEND", {});
  return png;
}

struct ScopedHeapOverride {
  size_t savedFree;
  size_t savedLargest;
  ScopedHeapOverride(size_t freeHeap, size_t maxAlloc)
      : savedFree(ESP.overrideFreeHeap), savedLargest(ESP.overrideMaxAllocHeap) {
    ESP.overrideFreeHeap = freeHeap;
    ESP.overrideMaxAllocHeap = maxAlloc;
  }
  ~ScopedHeapOverride() {
    ESP.overrideFreeHeap = savedFree;
    ESP.overrideMaxAllocHeap = savedLargest;
  }
};

}  // namespace

TEST_CASE("PngStreamDecoder decodes 800x600 RGBA PNG within X4 EpubReader 31.7 KB largest block") {
  constexpr uint32_t kW = 800;
  constexpr uint32_t kH = 600;
  constexpr int kDstH = 348;

  // Build an 800x600 RGBA image:
  // - x=0: fully transparent black (0,0,0,0) -> alpha-blended onto white = 255
  // - x=1: opaque black (0,0,0,255) -> 0
  // - x=2: 50% alpha black (0,0,0,128) -> ~127
  // - x=3..799: opaque mid-gray (128,128,128,255) -> 128
  std::vector<uint8_t> raw;
  raw.reserve(kH * (1u + kW * 4u));
  for (uint32_t y = 0; y < kH; ++y) {
    raw.push_back(0);  // filter None
    // x=0: transparent black
    raw.insert(raw.end(), {0, 0, 0, 0});
    // x=1: opaque black
    raw.insert(raw.end(), {0, 0, 0, 255});
    // x=2: semi-transparent black
    raw.insert(raw.end(), {0, 0, 0, 128});
    // x=3..799: opaque gray
    for (uint32_t x = 3; x < kW; ++x) {
      raw.insert(raw.end(), {128, 128, 128, 255});
    }
  }
  const std::vector<uint8_t> png = buildPng(kW, kH, 8, pngrow::kColorTruecolorAlpha, raw);

  // Mirror exact X4 EpubReader heap state: shared inflate window already
  // reserved, free=65320 B, largest=31732 B (where 59 KB PNGdec always fails).
  REQUIRE(InflateReader::ensureSharedWindow());
  ScopedHeapOverride heap(65320, 31732);

  VecSource vs{&png, 0};
  auto src = vs.asByteSource();

  int rowsCallbackCount = 0;
  int paintedDstRows = 0;
  int yields = 0;
  uint8_t sampleX0 = 0;
  uint8_t sampleX1 = 255;
  uint8_t sampleX2 = 0;
  uint8_t sampleX3 = 0;

  const auto res = pngstream::decodePngStream(
      src, kDstH,
      [&](int /*srcY*/, int firstDstY, int endDstY, const uint8_t* grayRow) {
        ++rowsCallbackCount;
        paintedDstRows += (endDstY - firstDstY);
        sampleX0 = grayRow[0];
        sampleX1 = grayRow[1];
        sampleX2 = grayRow[2];
        sampleX3 = grayRow[3];
        return true;
      },
      [&]() { ++yields; });

  CHECK(res.ok);
  CHECK(res.error == pngstream::DecodeError::None);
  CHECK(res.usedExistingSharedWindow);
  CHECK(res.budget.windowBytes == 0);
  CHECK(res.budget.largestSingleBlock == kW * 4u + 1u);
  CHECK(res.budget.largestSingleBlock <= 31732u);
  CHECK(paintedDstRows == kDstH);
  CHECK(rowsCallbackCount == kDstH);  // downscaled rows skipped without conversion
  CHECK(yields >= 18);
  CHECK(sampleX0 == 255);  // transparent -> white
  CHECK(sampleX1 == 0);    // opaque black -> 0
  CHECK(sampleX2 == 127);  // (0*128 + 255*127)/255 = 127
  CHECK(sampleX3 == 128);  // (128*77 + 128*150 + 128*29) >> 8 = 128

  // Shared window must remain reserved for EpubReader after decode.
  CHECK(InflateReader::hasSharedWindow());
  InflateReader::releaseSharedWindow();
}

TEST_CASE("PngStreamDecoder rejects PNGs exceeding available contiguous block or headroom") {
  constexpr uint32_t kW = 800;
  constexpr uint32_t kH = 2;
  std::vector<uint8_t> raw(kH * (1u + kW * 4u), 0);
  const std::vector<uint8_t> png = buildPng(kW, kH, 8, pngrow::kColorTruecolorAlpha, raw);

  SUBCASE("scanline exceeds largest free block even with shared window reserved") {
    REQUIRE(InflateReader::ensureSharedWindow());
    // 800x2 RGBA needs 3,201-byte scanline buffer; cap largest block below that.
    ScopedHeapOverride heap(65320, 2048);

    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    int calls = 0;
    const auto res = pngstream::decodePngStream(
        src, 2,
        [&](int, int, int, const uint8_t*) {
          ++calls;
          return true;
        },
        []() {});

    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::LowHeap);
    CHECK(calls == 0);
    InflateReader::releaseSharedWindow();
  }

  SUBCASE("no shared window and largest block below 32 KB") {
    InflateReader::releaseSharedWindow();
    REQUIRE_FALSE(InflateReader::hasSharedWindow());
    ScopedHeapOverride heap(65320, 31732);

    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    const auto res = pngstream::decodePngStream(src, 2, [](int, int, int, const uint8_t*) { return true; }, []() {});

    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::LowHeap);
    CHECK_FALSE(InflateReader::hasSharedWindow());
  }

  SUBCASE("insufficient free heap headroom") {
    REQUIRE(InflateReader::ensureSharedWindow());
    ScopedHeapOverride heap(18000, 16000);

    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    const auto res = pngstream::decodePngStream(src, 2, [](int, int, int, const uint8_t*) { return true; }, []() {});

    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::LowHeap);
    InflateReader::releaseSharedWindow();
  }

  SUBCASE("interlaced PNG reports Interlaced error for fallback handling") {
    const std::vector<uint8_t> interlacedPng =
        buildPng(4, 4, 8, pngrow::kColorGrayscale, std::vector<uint8_t>(20, 0), 1);
    REQUIRE(InflateReader::ensureSharedWindow());
    ScopedHeapOverride heap(120000, 64000);

    VecSource vs{&interlacedPng, 0};
    auto src = vs.asByteSource();
    const auto res = pngstream::decodePngStream(src, 4, [](int, int, int, const uint8_t*) { return true; }, []() {});

    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::Interlaced);
    InflateReader::releaseSharedWindow();
  }
}

TEST_CASE("PngStreamDecoder one-shot caller releases temporary shared window") {
  InflateReader::releaseSharedWindow();
  REQUIRE_FALSE(InflateReader::hasSharedWindow());

  // 4x2 grayscale PNG
  const std::vector<uint8_t> raw = {0, 10, 20, 30, 40, 0, 50, 60, 70, 80};
  const std::vector<uint8_t> png = buildPng(4, 2, 8, pngrow::kColorGrayscale, raw);

  ScopedHeapOverride heap(80000, 40000);
  VecSource vs{&png, 0};
  auto src = vs.asByteSource();
  std::vector<uint8_t> got;
  const auto res = pngstream::decodePngStream(
      src, 2,
      [&](int, int, int, const uint8_t* grayRow) {
        got.insert(got.end(), grayRow, grayRow + 4);
        return true;
      },
      []() {});

  CHECK(res.ok);
  CHECK_FALSE(res.usedExistingSharedWindow);
  CHECK(res.budget.windowBytes == 32768u);
  CHECK(got == std::vector<uint8_t>({10, 20, 30, 40, 50, 60, 70, 80}));
  // Temporary 32 KB window must be released after one-shot decode.
  CHECK_FALSE(InflateReader::hasSharedWindow());
}

TEST_CASE("PngStreamDecoder defilters all 5 PNG filter types accurately") {
  // 4x5 grayscale image; each row uses a different filter (0..4).
  const uint8_t expected[5][4] = {
      {10, 20, 30, 40}, {15, 25, 35, 50}, {20, 40, 60, 80}, {30, 50, 70, 90}, {12, 34, 56, 78},
  };

  std::vector<uint8_t> raw;
  for (int y = 0; y < 5; ++y) {
    const uint8_t f = static_cast<uint8_t>(y);
    raw.push_back(f);
    for (int x = 0; x < 4; ++x) {
      const uint8_t cur = expected[y][x];
      const uint8_t a = (x > 0) ? expected[y][x - 1] : 0;
      const uint8_t b = (y > 0) ? expected[y - 1][x] : 0;
      const uint8_t c = (x > 0 && y > 0) ? expected[y - 1][x - 1] : 0;
      uint8_t pred = 0;
      if (f == 1)
        pred = a;
      else if (f == 2)
        pred = b;
      else if (f == 3)
        pred = static_cast<uint8_t>((static_cast<unsigned>(a) + b) >> 1);
      else if (f == 4)
        pred = pngstream::detail::paethPredictor(a, b, c);
      raw.push_back(static_cast<uint8_t>(cur - pred));
    }
  }

  // Also test multi-chunk IDAT (7 bytes per chunk + interleaved ancillary chunks).
  const std::vector<uint8_t> png = buildPng(4, 5, 8, pngrow::kColorGrayscale, raw, 0, {}, {}, 7);

  REQUIRE(InflateReader::ensureSharedWindow());
  ScopedHeapOverride heap(65320, 31732);

  VecSource vs{&png, 0};
  auto src = vs.asByteSource();
  uint8_t decoded[5][4]{};
  const auto res = pngstream::decodePngStream(
      src, 5,
      [&](int srcY, int, int, const uint8_t* grayRow) {
        std::memcpy(decoded[srcY], grayRow, 4);
        return true;
      },
      []() {});

  REQUIRE(res.ok);
  for (int y = 0; y < 5; ++y) {
    for (int x = 0; x < 4; ++x) {
      CHECK(decoded[y][x] == expected[y][x]);
    }
  }
  InflateReader::releaseSharedWindow();
}

TEST_CASE("PngStreamDecoder handles indexed PLTE+tRNS, RGB+tRNS, 16-bit RGBA, and upscaling") {
  REQUIRE(InflateReader::ensureSharedWindow());
  ScopedHeapOverride heap(65320, 31732);

  SUBCASE("4-bit indexed PLTE with tRNS alpha") {
    // Palette: 0=black (0,0,0), 1=white (255,255,255), 2=black w/ alpha 0
    const std::vector<uint8_t> plte = {0, 0, 0, 255, 255, 255, 0, 0, 0};
    const std::vector<uint8_t> trns = {255, 255, 0};
    // 4x1 packed 4-bit: pixels [0, 1, 2, 0] -> bytes [0x01, 0x20]
    const std::vector<uint8_t> raw = {0, 0x01, 0x20};
    const std::vector<uint8_t> png = buildPng(4, 1, 4, pngrow::kColorIndexed, raw, 0, plte, trns);

    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    std::vector<uint8_t> row;
    const auto res = pngstream::decodePngStream(
        src, 1,
        [&](int, int, int, const uint8_t* g) {
          row.assign(g, g + 4);
          return true;
        },
        []() {});
    REQUIRE(res.ok);
    CHECK(row == std::vector<uint8_t>({0, 255, 255, 0}));
  }

  SUBCASE("8-bit RGB with tRNS color key") {
    // Transparent color key = (1, 2, 3)
    const std::vector<uint8_t> trns = {0, 1, 0, 2, 0, 3};
    const std::vector<uint8_t> raw = {0, 1, 2, 3, 0, 0, 0};
    const std::vector<uint8_t> png = buildPng(2, 1, 8, pngrow::kColorTruecolor, raw, 0, {}, trns);

    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    std::vector<uint8_t> row;
    const auto res = pngstream::decodePngStream(
        src, 1,
        [&](int, int, int, const uint8_t* g) {
          row.assign(g, g + 2);
          return true;
        },
        []() {});
    REQUIRE(res.ok);
    CHECK(row == std::vector<uint8_t>({255, 0}));
  }

  SUBCASE("16-bit RGBA and upscaling 2x2 -> 2x6") {
    // Row 0: opaque black, transparent black; Row 1: opaque white, opaque white
    const std::vector<uint8_t> raw = {
        0, 0,   0,   0,   0,   0,   0,   255, 255, 0,   0,   0,   0,   0,   0,   0,   0,
        0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    };
    const std::vector<uint8_t> png = buildPng(2, 2, 16, pngrow::kColorTruecolorAlpha, raw);

    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    int totalDstRows = 0;
    std::vector<uint8_t> row0;
    const auto res = pngstream::decodePngStream(
        src, 6,
        [&](int srcY, int firstDstY, int endDstY, const uint8_t* g) {
          totalDstRows += (endDstY - firstDstY);
          if (srcY == 0) row0.assign(g, g + 2);
          return true;
        },
        []() {});
    REQUIRE(res.ok);
    CHECK(totalDstRows == 6);
    CHECK(row0 == std::vector<uint8_t>({0, 255}));
  }

  InflateReader::releaseSharedWindow();
}

TEST_CASE("PngStreamDecoder rejects corrupt and truncated PNG streams cleanly") {
  REQUIRE(InflateReader::ensureSharedWindow());
  ScopedHeapOverride heap(65320, 31732);

  SUBCASE("bad signature") {
    const std::vector<uint8_t> bad = {'N', 'O', 'P', 'E', 0, 0, 0, 0};
    VecSource vs{&bad, 0};
    auto src = vs.asByteSource();
    const auto res = pngstream::decodePngStream(src, 4, [](int, int, int, const uint8_t*) { return true; }, []() {});
    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::BadHeader);
  }

  SUBCASE("invalid filter type 5") {
    const std::vector<uint8_t> raw = {5, 0, 0, 0, 0};
    const std::vector<uint8_t> png = buildPng(4, 1, 8, pngrow::kColorGrayscale, raw);
    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    const auto res = pngstream::decodePngStream(src, 1, [](int, int, int, const uint8_t*) { return true; }, []() {});
    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::CorruptStream);
  }

  SUBCASE("truncated IDAT stream") {
    const std::vector<uint8_t> raw = {0, 1, 2, 3, 4, 0, 5, 6, 7, 8};
    std::vector<uint8_t> png = buildPng(4, 2, 8, pngrow::kColorGrayscale, raw);
    png.resize(png.size() - 23);  // chop IEND (12) + CRC (4) + Adler32 (4) + 3 bytes of pixel payload
    VecSource vs{&png, 0};
    auto src = vs.asByteSource();
    const auto res = pngstream::decodePngStream(src, 2, [](int, int, int, const uint8_t*) { return true; }, []() {});
    CHECK_FALSE(res.ok);
    CHECK(res.error == pngstream::DecodeError::CorruptStream);
  }

  InflateReader::releaseSharedWindow();
}

TEST_CASE("PngStreamDecoder decodes real Huffman-compressed RGBA PNG") {
  static constexpr std::array<uint8_t, 76> kHuffPng = {
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
      0x08, 0x00, 0x00, 0x00, 0x04, 0x08, 0x06, 0x00, 0x00, 0x00, 0xb3, 0xcd, 0x7e, 0xf0, 0x00, 0x00, 0x00, 0x13, 0x49,
      0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0x60, 0x60, 0x60, 0xf8, 0x8f, 0x86, 0x31, 0x00, 0x8d, 0x15, 0x00, 0x00, 0x84,
      0x38, 0x0f, 0xf1, 0xb6, 0xc7, 0xf6, 0x90, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
  const std::vector<uint8_t> png(kHuffPng.begin(), kHuffPng.end());

  REQUIRE(InflateReader::ensureSharedWindow());
  ScopedHeapOverride heap(65320, 31732);

  VecSource vs{&png, 0};
  auto src = vs.asByteSource();
  int rows = 0;
  std::vector<uint8_t> lastRow;
  const auto res = pngstream::decodePngStream(
      src, 4,
      [&](int, int, int, const uint8_t* g) {
        ++rows;
        lastRow.assign(g, g + 8);
        return true;
      },
      []() {});

  REQUIRE(res.ok);
  CHECK(rows == 4);
  CHECK(lastRow == std::vector<uint8_t>({0, 0, 0, 0, 255, 255, 255, 255}));
  InflateReader::releaseSharedWindow();
}
