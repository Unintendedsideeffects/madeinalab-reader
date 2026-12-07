#include <cstdint>
#include <cstring>
#include <vector>

#include "Bitmap.h"
#include "PackBitsCodec.h"
#include "doctest/doctest.h"
#include "test/mock/HalStorage.h"

namespace {

std::vector<uint8_t> make1BitBmp(const int width, const int height, const bool topDown, const bool invertedPalette,
                                 const std::vector<uint8_t>& rowFillBytes) {
  const int rowBytes = (width + 31) / 32 * 4;
  const uint32_t imageSize = static_cast<uint32_t>(rowBytes * height);
  const uint32_t fileSize = 62u + imageSize;
  std::vector<uint8_t> out;
  out.reserve(fileSize);

  auto push16 = [&](uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  };
  auto push32 = [&](uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
  };

  out.push_back('B');
  out.push_back('M');
  push32(fileSize);
  push32(0);
  push32(62);

  push32(40);
  push32(static_cast<uint32_t>(width));
  push32(static_cast<uint32_t>(topDown ? -height : height));
  push16(1);
  push16(1);
  push32(0);
  push32(imageSize);
  push32(2835);
  push32(2835);
  push32(2);
  push32(2);

  if (invertedPalette) {
    // 0 = white, 1 = black
    out.insert(out.end(), {0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00});
  } else {
    // 0 = black, 1 = white
    out.insert(out.end(), {0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00});
  }

  for (int r = 0; r < height; ++r) {
    const uint8_t fill = rowFillBytes[static_cast<size_t>(r) % rowFillBytes.size()];
    for (int b = 0; b < rowBytes; ++b) {
      out.push_back(fill);
    }
  }
  return out;
}

}  // namespace

TEST_CASE("PackBitsCodec round-trips uniform, dithered, and mixed 1-bit buffers") {
  SUBCASE("uniform white 48 KB framebuffer compresses heavily") {
    const std::vector<uint8_t> white(48000, 0xFF);
    const size_t expectedSize = gfx::packbits::encodedSize(white.data(), white.size());
    CHECK(expectedSize < 1000);
    std::vector<uint8_t> encoded(expectedSize);
    REQUIRE(gfx::packbits::encode(white.data(), white.size(), encoded.data(), encoded.size()) == expectedSize);

    std::vector<uint8_t> decoded(white.size(), 0x00);
    REQUIRE(gfx::packbits::decode(encoded.data(), encoded.size(), decoded.data(), decoded.size()));
    CHECK(decoded == white);
  }

  SUBCASE("high-frequency dithered pattern round-trips cleanly") {
    std::vector<uint8_t> dither(4096);
    for (size_t i = 0; i < dither.size(); ++i) {
      dither[i] = static_cast<uint8_t>((i * 73u + 19u) & 0xFFu);
    }
    const size_t sz = gfx::packbits::encodedSize(dither.data(), dither.size());
    std::vector<uint8_t> encoded(sz);
    REQUIRE(gfx::packbits::encode(dither.data(), dither.size(), encoded.data(), encoded.size()) == sz);

    std::vector<uint8_t> decoded(dither.size(), 0);
    REQUIRE(gfx::packbits::decode(encoded.data(), encoded.size(), decoded.data(), decoded.size()));
    CHECK(decoded == dither);
  }

  SUBCASE("mixed runs and literals across 128-byte boundary") {
    std::vector<uint8_t> mixed;
    mixed.insert(mixed.end(), 200, 0xFF);
    for (int i = 0; i < 150; ++i) mixed.push_back(static_cast<uint8_t>(i));
    mixed.insert(mixed.end(), 3, 0x00);
    mixed.push_back(0xAA);
    mixed.push_back(0xAA);
    mixed.push_back(0x55);
    mixed.insert(mixed.end(), 129, 0x00);

    const size_t sz = gfx::packbits::encodedSize(mixed.data(), mixed.size());
    std::vector<uint8_t> encoded(sz);
    REQUIRE(gfx::packbits::encode(mixed.data(), mixed.size(), encoded.data(), encoded.size()) == sz);
    CHECK(gfx::packbits::encode(mixed.data(), mixed.size(), encoded.data(), sz - 1) == 0);

    std::vector<uint8_t> decoded(mixed.size(), 0x42);
    REQUIRE(gfx::packbits::decode(encoded.data(), encoded.size(), decoded.data(), decoded.size()));
    CHECK(decoded == mixed);
  }

  SUBCASE("decode rejects truncated, overrun, and trailing-garbage streams") {
    uint8_t dst[8] = {};
    const uint8_t truncLit[] = {0x05, 0xAA, 0xBB};
    CHECK_FALSE(gfx::packbits::decode(truncLit, sizeof(truncLit), dst, sizeof(dst)));

    const uint8_t truncRun[] = {0xFD};  // repeat 4, missing value byte
    CHECK_FALSE(gfx::packbits::decode(truncRun, sizeof(truncRun), dst, sizeof(dst)));

    const uint8_t overrunRun[] = {0xF0, 0xFF};  // repeat 17 into 8-byte dst
    CHECK_FALSE(gfx::packbits::decode(overrunRun, sizeof(overrunRun), dst, sizeof(dst)));

    // -128 (0x80) no-op followed by valid 8-byte run succeeds.
    const uint8_t withNoop[] = {0x80, 0xF9, 0x5A};
    REQUIRE(gfx::packbits::decode(withNoop, sizeof(withNoop), dst, sizeof(dst)));
    for (uint8_t b : dst) CHECK(b == 0x5A);
  }
}

TEST_CASE("Bitmap readRawRows, skipRawRows, and get1BitPolarity work on standard and inverted BMPs") {
  Storage.reset();
  const auto stdBmp = make1BitBmp(32, 6, true, false, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66});
  {
    HalFile out;
    REQUIRE(Storage.openFileForWrite("TEST", "/std.bmp", out));
    REQUIRE(out.write(stdBmp.data(), stdBmp.size()) == stdBmp.size());
  }

  {
    HalFile in;
    REQUIRE(Storage.openFileForRead("TEST", "/std.bmp", in));
    Bitmap bmp(in);
    REQUIRE(bmp.parseHeaders() == BmpReaderError::Ok);
    CHECK(bmp.is1Bit());
    CHECK(bmp.getRowBytes() == 4);

    bool zeroIsBlack = false;
    bool oneIsBlack = true;
    bmp.get1BitPolarity(zeroIsBlack, oneIsBlack);
    CHECK(zeroIsBlack);
    CHECK_FALSE(oneIsBlack);

    REQUIRE(bmp.skipRawRows(2) == BmpReaderError::Ok);
    uint8_t strip[12] = {};
    REQUIRE(bmp.readRawRows(strip, 3) == BmpReaderError::Ok);
    CHECK(strip[0] == 0x33);
    CHECK(strip[4] == 0x44);
    CHECK(strip[8] == 0x55);
  }

  const auto invBmp = make1BitBmp(16, 2, true, true, {0xAA, 0x55});
  {
    HalFile out;
    REQUIRE(Storage.openFileForWrite("TEST", "/inv.bmp", out));
    REQUIRE(out.write(invBmp.data(), invBmp.size()) == invBmp.size());
  }

  {
    HalFile in;
    REQUIRE(Storage.openFileForRead("TEST", "/inv.bmp", in));
    Bitmap bmp(in);
    REQUIRE(bmp.parseHeaders() == BmpReaderError::Ok);
    bool zeroIsBlack = true;
    bool oneIsBlack = false;
    bmp.get1BitPolarity(zeroIsBlack, oneIsBlack);
    CHECK_FALSE(zeroIsBlack);
    CHECK(oneIsBlack);
  }
}
