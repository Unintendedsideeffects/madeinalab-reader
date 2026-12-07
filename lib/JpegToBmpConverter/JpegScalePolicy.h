#pragma once

#include <algorithm>

namespace jpegscale {

struct DecodePlan {
  int scaleDenom = 1;     // 1, 2, 4, or 8
  int effectiveSrcW = 0;  // decoded grid width
  int effectiveSrcH = 0;  // decoded grid height
  int maxMcuHeight = 16;  // max rows per MCU callback at this scale
};

// Choose JPEGDEC coarse decode-time scale factor (1, 1/2, 1/4, or 1/8) so we
// never decode full-resolution DCT coefficients or allocate full-width MCU
// buffers when generating smaller cover thumbnails.
//
// Progressive JPEGs are always decoded at 1/8 (JPEGDEC forces DC-only decode).
// Baseline JPEGs use the largest power-of-two denominator whose output is still
// >= the target dimensions on the controlling axis (crop = cover, !crop = fit).
inline DecodePlan chooseDecodePlan(const int srcW, const int srcH, const int targetW, const int targetH,
                                   const bool crop, const bool progressive) {
  DecodePlan plan{};
  if (srcW <= 0 || srcH <= 0) {
    return plan;
  }

  int denom = 1;
  if (progressive) {
    denom = 8;
  } else if (targetW > 0 && targetH > 0) {
    const float scaleW = static_cast<float>(targetW) / static_cast<float>(srcW);
    const float scaleH = static_cast<float>(targetH) / static_cast<float>(srcH);
    const float requiredScale = crop ? std::max(scaleW, scaleH) : std::min(scaleW, scaleH);
    if (requiredScale <= 0.125f) {
      denom = 8;
    } else if (requiredScale <= 0.25f) {
      denom = 4;
    } else if (requiredScale <= 0.5f) {
      denom = 2;
    }
  }

  plan.scaleDenom = denom;
  plan.effectiveSrcW = std::max(1, (srcW + denom - 1) / denom);
  plan.effectiveSrcH = std::max(1, (srcH + denom - 1) / denom);
  plan.maxMcuHeight = std::max(2, 16 / denom);
  return plan;
}

}  // namespace jpegscale
