#include <vector>

#include "PerspectiveProjection.h"
#include "doctest/doctest.h"

TEST_CASE("Perspective projection covers the full trapezoid height on upscale and downscale") {
  constexpr int w = 75;
  constexpr int hL = 417;
  constexpr int hR = 380;

  CHECK(gfx::perspectiveColumnHeight(0, w, hL, hR) == hL);
  CHECK(gfx::perspectiveColumnHeight(w - 1, w, hL, hR) == hR);
  CHECK(gfx::perspectiveColumnTop(hL, hL) == 0);
  CHECK(gfx::perspectiveColumnTop(hR, hL) == (hL - hR) / 2);

  for (const int srcH : {300, 390, 540}) {
    for (const int colH : {hL, hR}) {
      std::vector<int> hits(static_cast<size_t>(colH), 0);
      for (int row = 0; row < srcH; ++row) {
        const auto span = gfx::perspectiveRowSpan(row, srcH, colH);
        CHECK(span.start >= 0);
        CHECK(span.end <= colH);
        CHECK(span.start <= span.end);
        for (int dy = span.start; dy < span.end; ++dy) {
          hits[static_cast<size_t>(dy)]++;
        }
      }
      for (int dy = 0; dy < colH; ++dy) {
        CHECK(hits[static_cast<size_t>(dy)] == 1);
      }
    }
  }
}

TEST_CASE("Perspective projection guards degenerate dimensions") {
  CHECK(gfx::perspectiveColumnHeight(0, 1, 200, 100) == 200);
  CHECK(gfx::perspectiveSourceX(0, 0, 200) == 0);
  const auto empty = gfx::perspectiveRowSpan(0, 0, 100);
  CHECK(empty.start == 0);
  CHECK(empty.end == 0);
}
