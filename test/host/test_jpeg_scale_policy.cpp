#include "doctest/doctest.h"
#include "lib/JpegToBmpConverter/JpegScalePolicy.h"

TEST_CASE("JpegScalePolicy selects optimal decode-time downscale for baseline JPEGs") {
  SUBCASE("600x902 book cover -> 296x468 center thumb stays 1x (scale 0.519)") {
    const auto plan = jpegscale::chooseDecodePlan(600, 902, 296, 468, true, false);
    CHECK(plan.scaleDenom == 1);
    CHECK(plan.effectiveSrcW == 600);
    CHECK(plan.effectiveSrcH == 902);
    CHECK(plan.maxMcuHeight == 16);
  }

  SUBCASE("600x902 book cover -> 144x240 thumb uses 1/2 decode scale (4x smaller MCU)") {
    const auto plan = jpegscale::chooseDecodePlan(600, 902, 144, 240, true, false);
    CHECK(plan.scaleDenom == 2);
    CHECK(plan.effectiveSrcW == 300);
    CHECK(plan.effectiveSrcH == 451);
    CHECK(plan.maxMcuHeight == 8);
  }

  SUBCASE("600x902 book cover -> 120x120 icon uses 1/4 decode scale (16x smaller MCU)") {
    const auto plan = jpegscale::chooseDecodePlan(600, 902, 120, 120, true, false);
    CHECK(plan.scaleDenom == 4);
    CHECK(plan.effectiveSrcW == 150);
    CHECK(plan.effectiveSrcH == 226);
    CHECK(plan.maxMcuHeight == 4);
  }

  SUBCASE("1600x2400 high-res cover -> 296x468 center uses 1/4 decode scale") {
    const auto plan = jpegscale::chooseDecodePlan(1600, 2400, 296, 468, true, false);
    CHECK(plan.scaleDenom == 4);
    CHECK(plan.effectiveSrcW == 400);
    CHECK(plan.effectiveSrcH == 600);
    CHECK(plan.maxMcuHeight == 4);
  }

  SUBCASE("1600x2400 high-res cover -> 144x240 thumb uses 1/8 decode scale") {
    const auto plan = jpegscale::chooseDecodePlan(1600, 2400, 144, 240, true, false);
    CHECK(plan.scaleDenom == 8);
    CHECK(plan.effectiveSrcW == 200);
    CHECK(plan.effectiveSrcH == 300);
    CHECK(plan.maxMcuHeight == 2);
  }

  SUBCASE("progressive JPEG always forces 1/8 decode scale") {
    const auto plan = jpegscale::chooseDecodePlan(800, 1200, 480, 800, true, true);
    CHECK(plan.scaleDenom == 8);
    CHECK(plan.effectiveSrcW == 100);
    CHECK(plan.effectiveSrcH == 150);
    CHECK(plan.maxMcuHeight == 2);
  }

  SUBCASE("non-crop fit mode uses min axis scale") {
    // 1000x2000 into 400x400: scaleW=0.4, scaleH=0.2 -> fit uses 0.2 (1/4), crop uses 0.4 (1/2)
    const auto fit = jpegscale::chooseDecodePlan(1000, 2000, 400, 400, false, false);
    const auto crop = jpegscale::chooseDecodePlan(1000, 2000, 400, 400, true, false);
    CHECK(fit.scaleDenom == 4);
    CHECK(crop.scaleDenom == 2);
  }
}
