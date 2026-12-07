#include "doctest/doctest.h"
#include "src/util/CoverThumbSizes.h"

TEST_CASE("cover thumb size registry is non-empty and unique") {
  coverthumbs::Size sizes[8] = {};
  const int count = coverthumbs::all(sizes, 8);

  CHECK(count > 0);
  CHECK(count <= 8);

  for (int i = 0; i < count; ++i) {
    CHECK(sizes[i].height > 0);
    CHECK(sizes[i].width >= 0);
    for (int j = i + 1; j < count; ++j) {
      const bool sameSize = sizes[i].width == sizes[j].width && sizes[i].height == sizes[j].height;
      CHECK_FALSE(sameSize);
    }
  }
}

TEST_CASE("cover thumb size registry uses exact carousel center and reuses shared 226px Lyra thumb for side cards") {
  coverthumbs::Size sizes[8] = {};
  const int count = coverthumbs::all(sizes, 8);
  bool hasSharedSide = false;
  bool hasExactCenter = false;
  bool hasLegacySide = false;
  for (int i = 0; i < count; ++i) {
    if (sizes[i].width == 0 && sizes[i].height == LyraCarouselTheme::kSideCoverH) hasSharedSide = true;
    if (sizes[i].width == 296 && sizes[i].height == 468) hasExactCenter = true;
    if (sizes[i].width == 200 && sizes[i].height == 390) hasLegacySide = true;
  }
  CHECK(hasSharedSide);
  CHECK(hasExactCenter);
  CHECK_FALSE(hasLegacySide);
}
