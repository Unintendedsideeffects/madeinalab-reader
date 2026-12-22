#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "PngRowExpansion.h"
#include "PngToFramebufferConverter.h"
#include "doctest/doctest.h"

namespace {

using DrawnPixel = std::pair<int, bool>;

std::vector<DrawnPixel> collectOverlayRow(const uint8_t* pixels, int srcWidth, int dstWidth, int dstXOrigin,
                                          int screenW, int pixelType, int bitsPerSample, const uint8_t* palette,
                                          int hasAlpha, int32_t transparentColor) {
  std::vector<DrawnPixel> drawn;
  pngrow::renderOverlayRow(pixels, srcWidth, dstWidth, dstXOrigin, screenW, pixelType, bitsPerSample, palette, hasAlpha,
                           transparentColor, [&drawn](int outX, bool isBlack) { drawn.emplace_back(outX, isBlack); });
  return drawn;
}

}  // namespace

TEST_CASE("renderOverlayRow: 1-bit grayscale unpacks samples and compares tRNS before expansion") {
  // 0b10110000 -> samples [1, 0, 1, 1, 0, 0, 0, 0] -> grays [255, 0, 255, 255, 0, 0, 0, 0].
  const uint8_t row[] = {0b10110000};

  // Without transparency: 0 -> black (true), 1 -> white (false).
  const auto opaque = collectOverlayRow(row, 8, 8, 0, 8, pngrow::kColorGrayscale, 1, nullptr, 0, -1);
  const std::vector<DrawnPixel> expectedOpaque = {
      {0, false}, {1, true}, {2, false}, {3, false}, {4, true}, {5, true}, {6, true}, {7, true},
  };
  CHECK(opaque == expectedOpaque);

  // Raw sample 1 is transparent (white -> skipped); only raw sample 0 pixels draw black.
  // If tRNS were compared after expanding 1 -> 255, none of the white pixels would match.
  const auto whiteTransparent = collectOverlayRow(row, 8, 8, 0, 8, pngrow::kColorGrayscale, 1, nullptr, 1, 1);
  const std::vector<DrawnPixel> expectedWhiteTransparent = {
      {1, true}, {4, true}, {5, true}, {6, true}, {7, true},
  };
  CHECK(whiteTransparent == expectedWhiteTransparent);

  // Raw sample 0 is transparent -> only raw sample 1 pixels draw white.
  const auto blackTransparent = collectOverlayRow(row, 8, 8, 0, 8, pngrow::kColorGrayscale, 1, nullptr, 1, 0);
  const std::vector<DrawnPixel> expectedBlackTransparent = {
      {0, false},
      {2, false},
      {3, false},
  };
  CHECK(blackTransparent == expectedBlackTransparent);
}

TEST_CASE("renderOverlayRow: 2-bit grayscale unpacks samples and matches raw tRNS value") {
  // 0b00011011 -> samples [0, 1, 2, 3] -> grays [0, 85, 170, 255].
  const uint8_t row[] = {0b00011011};

  // Sample 2 (expanded 170) marked transparent via raw value 2.
  const auto drawn = collectOverlayRow(row, 4, 4, 10, 20, pngrow::kColorGrayscale, 2, nullptr, 1, 2);
  const std::vector<DrawnPixel> expected = {
      {10, true},   // sample 0 -> gray 0 (black)
      {11, true},   // sample 1 -> gray 85 (black)
      {13, false},  // sample 3 -> gray 255 (white)
  };
  CHECK(drawn == expected);
}

TEST_CASE("renderOverlayRow: 4-bit grayscale unpacks nibbles and matches raw tRNS value") {
  // 0x07, 0x8F -> samples [0, 7, 8, 15] -> grays [0, 119, 136, 255].
  const uint8_t row[] = {0x07, 0x8F};

  // Raw sample 7 (expanded 119) is transparent; sample 8 (136) stays opaque white.
  const auto drawn = collectOverlayRow(row, 4, 4, 0, 4, pngrow::kColorGrayscale, 4, nullptr, 1, 7);
  const std::vector<DrawnPixel> expected = {
      {0, true},   // sample 0 -> gray 0
      {2, false},  // sample 8 -> gray 136
      {3, false},  // sample 15 -> gray 255
  };
  CHECK(drawn == expected);
}

TEST_CASE("renderOverlayRow: 8-bit grayscale handles transparency and black/white threshold") {
  const uint8_t row[] = {0, 100, 127, 128, 255};
  const auto drawn = collectOverlayRow(row, 5, 5, 0, 5, pngrow::kColorGrayscale, 8, nullptr, 1, 100);
  const std::vector<DrawnPixel> expected = {
      {0, true},   // gray 0 < 128
      {2, true},   // gray 127 < 128
      {3, false},  // gray 128 >= 128
      {4, false},  // gray 255 >= 128
  };
  CHECK(drawn == expected);
}

TEST_CASE("renderOverlayRow: 1-bit indexed unpacks palette indices with tRNS alpha") {
  std::array<uint8_t, 1024> palette{};
  palette.fill(255);
  // Index 0: black, opaque.
  palette[0] = 0;
  palette[1] = 0;
  palette[2] = 0;
  palette[768 + 0] = 255;
  // Index 1: white, transparent.
  palette[3] = 255;
  palette[4] = 255;
  palette[5] = 255;
  palette[768 + 1] = 0;

  // 0b01001101 -> indices [0, 1, 0, 0, 1, 1, 0, 1].
  const uint8_t row[] = {0b01001101};
  const auto drawn = collectOverlayRow(row, 8, 8, 0, 8, pngrow::kColorIndexed, 1, palette.data(), 1, -1);
  const std::vector<DrawnPixel> expected = {{0, true}, {2, true}, {3, true}, {6, true}};
  CHECK(drawn == expected);
}

TEST_CASE("renderOverlayRow: 2-bit indexed applies luma weights and alpha threshold 128") {
  std::array<uint8_t, 1024> palette{};
  palette.fill(255);
  // Index 0: pure red -> luma (255*77)>>8 = 76 (< 128 -> black), alpha 255 (drawn).
  palette[0 * 3 + 0] = 255;
  palette[0 * 3 + 1] = 0;
  palette[0 * 3 + 2] = 0;
  palette[768 + 0] = 255;
  // Index 1: pure green -> luma (255*150)>>8 = 149 (>= 128 -> white), alpha 128 (drawn).
  palette[1 * 3 + 0] = 0;
  palette[1 * 3 + 1] = 255;
  palette[1 * 3 + 2] = 0;
  palette[768 + 1] = 128;
  // Index 2: black, alpha 127 (< 128 -> transparent).
  palette[2 * 3 + 0] = 0;
  palette[2 * 3 + 1] = 0;
  palette[2 * 3 + 2] = 0;
  palette[768 + 2] = 127;
  // Index 3: white, alpha 0 (transparent).
  palette[3 * 3 + 0] = 255;
  palette[3 * 3 + 1] = 255;
  palette[3 * 3 + 2] = 255;
  palette[768 + 3] = 0;

  // 0b00011011 -> indices [0, 1, 2, 3].
  const uint8_t row[] = {0b00011011};
  const auto drawn = collectOverlayRow(row, 4, 4, 0, 4, pngrow::kColorIndexed, 2, palette.data(), 1, -1);
  const std::vector<DrawnPixel> expected = {{0, true}, {1, false}};
  CHECK(drawn == expected);
}

TEST_CASE("renderOverlayRow: 4-bit indexed unpacks 16-colour rows with palette transparency") {
  std::array<uint8_t, 1024> palette{};
  palette.fill(255);
  // Index 2: dark gray (30,30,30), opaque.
  palette[2 * 3 + 0] = palette[2 * 3 + 1] = palette[2 * 3 + 2] = 30;
  palette[768 + 2] = 255;
  // Index 10: white, transparent.
  palette[10 * 3 + 0] = palette[10 * 3 + 1] = palette[10 * 3 + 2] = 255;
  palette[768 + 10] = 0;
  // Index 15: light gray (220,220,220), opaque.
  palette[15 * 3 + 0] = palette[15 * 3 + 1] = palette[15 * 3 + 2] = 220;
  palette[768 + 15] = 200;

  // 5 pixels packed into 3 bytes: [2, 10, 15, 10, 2] (trailing nibble ignored).
  const uint8_t row[] = {0x2A, 0xFA, 0x20};
  const auto drawn = collectOverlayRow(row, 5, 5, 0, 5, pngrow::kColorIndexed, 4, palette.data(), 1, -1);
  const std::vector<DrawnPixel> expected = {{0, true}, {2, false}, {4, true}};
  CHECK(drawn == expected);
}

TEST_CASE("renderOverlayRow: 8-bit indexed honours hasAlpha flag and high palette indices") {
  std::array<uint8_t, 1024> palette{};
  palette.fill(255);
  palette[12 * 3 + 0] = palette[12 * 3 + 1] = palette[12 * 3 + 2] = 10;
  palette[768 + 12] = 0;  // transparent when hasAlpha=1
  palette[200 * 3 + 0] = palette[200 * 3 + 1] = palette[200 * 3 + 2] = 240;
  palette[768 + 200] = 255;

  const uint8_t row[] = {12, 200};

  const auto withAlpha = collectOverlayRow(row, 2, 2, 0, 2, pngrow::kColorIndexed, 8, palette.data(), 1, -1);
  CHECK(withAlpha == std::vector<DrawnPixel>{{1, false}});

  const auto withoutAlpha = collectOverlayRow(row, 2, 2, 0, 2, pngrow::kColorIndexed, 8, palette.data(), 0, -1);
  CHECK(withoutAlpha == std::vector<DrawnPixel>{{0, true}, {1, false}});
}

TEST_CASE("renderOverlayRow: clips horizontally to [0, screenW) and downscales cleanly") {
  // 4-bit grayscale: [0, 15, 0, 15] downscaled to dstWidth=2 -> picks srcX 0 and 2 (both black).
  const uint8_t row[] = {0x0F, 0x0F};
  const auto scaled = collectOverlayRow(row, 4, 2, 0, 10, pngrow::kColorGrayscale, 4, nullptr, 0, -1);
  CHECK(scaled == std::vector<DrawnPixel>{{0, true}, {1, true}});

  // Clipping: dstXOrigin=-1, screenW=2 over 4 pixels -> only outX 0 and 1 emit (srcX 1 and 2).
  const auto clipped = collectOverlayRow(row, 4, 4, -1, 2, pngrow::kColorGrayscale, 4, nullptr, 0, -1);
  CHECK(clipped == std::vector<DrawnPixel>{{0, false}, {1, true}});
}

TEST_CASE("PngToFramebufferConverter::validateDimensions rejects zero and over-limit sizes") {
  CHECK_FALSE(PngToFramebufferConverter::validateDimensions(0, 100));
  CHECK_FALSE(PngToFramebufferConverter::validateDimensions(100, 0));
  CHECK_FALSE(PngToFramebufferConverter::validateDimensions(-1, 100));
  CHECK_FALSE(PngToFramebufferConverter::validateDimensions(4096, 4096));  // 16 MP > 8 MP
  CHECK(PngToFramebufferConverter::validateDimensions(480, 800));
  CHECK(PngToFramebufferConverter::validateDimensions(2048, 4096));  // exact 8 MP boundary
}
