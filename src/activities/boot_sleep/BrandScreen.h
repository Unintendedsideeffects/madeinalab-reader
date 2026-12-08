#pragma once

#include <GfxRenderer.h>

#include <algorithm>
#include <memory>
#include <new>

#include "fontIds.h"
#include "images/Logo360.h"

namespace BrandScreen {

inline constexpr uint16_t kLogoSize = kLogo360Size;
inline constexpr int kTitleGap = 10;
inline constexpr int kSubtitleGap = 35;
inline constexpr int kTitleOffsetFromCenter = kLogoSize / 2 + kTitleGap;
inline constexpr int kSubtitleOffsetFromCenter = kLogoSize / 2 + kSubtitleGap;

// The logo is stored run-length encoded to save flash; it is expanded into a temporary
// heap buffer only while the boot or sleep screen is drawn.
inline void drawLogo(const GfxRenderer& renderer, const int pageWidth, const int pageHeight) {
  std::unique_ptr<uint8_t[]> bitmap(new (std::nothrow) uint8_t[kLogo360RawBytes]);
  if (!bitmap) return;
  uint8_t* const out = bitmap.get();
  size_t written = 0;
  for (size_t i = 0; i + 1 < sizeof(Logo360Rle) && written < kLogo360RawBytes; i += 2) {
    const size_t count = std::min<size_t>(Logo360Rle[i], kLogo360RawBytes - written);
    std::fill_n(out + written, count, Logo360Rle[i + 1]);
    written += count;
  }
  if (written != kLogo360RawBytes) return;
  renderer.drawImage(out, (pageWidth - kLogoSize) / 2, (pageHeight - kLogoSize) / 2, kLogoSize, kLogoSize);
}

inline void drawTitle(const GfxRenderer& renderer, const int pageHeight) {
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + kTitleOffsetFromCenter, "MADEINALAB", true,
                            EpdFontFamily::BOLD);
}

inline void drawSubtitle(const GfxRenderer& renderer, const int pageHeight, const char* text) {
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + kSubtitleOffsetFromCenter, text, true);
}

}  // namespace BrandScreen
