#include "components/themes/madeinalab/MadeInALabTheme.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "core/features/FeatureModules.h"
#include "fontIds.h"
#include "util/BookProgressDataStore.h"
#include "util/PokemonProgress.h"
#include "util/PokemonSpriteCache.h"
#include "util/RecentBooksStore.h"

namespace {

constexpr int kPad = MadeInALabMetrics::values.contentSidePadding;
constexpr int kShadowOffset = 4;
constexpr int kDetentWidth = 3;
constexpr int kIconSize = 18;
constexpr int kMaxListValueWidth = 200;
constexpr int kSectionHeaderTopGap = 8;

// Orientation-safe 1-bit geometric vector icons (18x18 nominal).
// Drawn with line/rect primitives so stroke weight matches the theme and icons
// invert cleanly to white-on-black inside selected rows in every orientation.
void drawGeometricIcon(const GfxRenderer& renderer, const UIIcon icon, const int x, const int y, const bool fg) {
  switch (icon) {
    case UIIcon::Folder: {
      // Architectural folder with top-left index tab
      renderer.drawRect(x + 1, y + 4, 16, 12, fg);
      renderer.drawLine(x + 1, y + 4, x + 1, y + 2, fg);
      renderer.drawLine(x + 1, y + 2, x + 7, y + 2, fg);
      renderer.drawLine(x + 7, y + 2, x + 9, y + 4, fg);
      renderer.drawLine(x + 1, y + 7, x + 16, y + 7, fg);
      break;
    }
    case UIIcon::Book: {
      // Monograph cover with left spine bar and title rules
      renderer.drawRect(x + 2, y + 1, 14, 16, fg);
      renderer.fillRect(x + 2, y + 1, 3, 16, fg);
      renderer.drawLine(x + 7, y + 5, x + 13, y + 5, fg);
      renderer.drawLine(x + 7, y + 8, x + 12, y + 8, fg);
      break;
    }
    case UIIcon::Text: {
      // Document sheet with three ruled lines
      renderer.drawRect(x + 2, y + 1, 14, 16, fg);
      renderer.drawLine(x + 5, y + 5, x + 13, y + 5, fg);
      renderer.drawLine(x + 5, y + 9, x + 13, y + 9, fg);
      renderer.drawLine(x + 5, y + 13, x + 10, y + 13, fg);
      break;
    }
    case UIIcon::Image: {
      // Framed plate with geometric mountain ridge and sun square
      renderer.drawRect(x + 1, y + 2, 16, 14, fg);
      renderer.fillRect(x + 12, y + 5, 2, 2, fg);
      renderer.drawLine(x + 2, y + 14, x + 7, y + 8, fg);
      renderer.drawLine(x + 7, y + 8, x + 11, y + 12, fg);
      renderer.drawLine(x + 11, y + 12, x + 13, y + 10, fg);
      renderer.drawLine(x + 13, y + 10, x + 16, y + 14, fg);
      break;
    }
    case UIIcon::File: {
      // Sheet with folded top-right corner
      renderer.drawLine(x + 3, y + 1, x + 11, y + 1, fg);
      renderer.drawLine(x + 11, y + 1, x + 15, y + 5, fg);
      renderer.drawLine(x + 15, y + 5, x + 15, y + 16, fg);
      renderer.drawLine(x + 3, y + 16, x + 15, y + 16, fg);
      renderer.drawLine(x + 3, y + 1, x + 3, y + 16, fg);
      renderer.drawLine(x + 11, y + 1, x + 11, y + 5, fg);
      renderer.drawLine(x + 11, y + 5, x + 15, y + 5, fg);
      break;
    }
    case UIIcon::Recent: {
      // Square instrument clock with 90-degree hands
      renderer.drawRect(x + 2, y + 2, 14, 14, fg);
      renderer.drawLine(x + 9, y + 5, x + 9, y + 9, fg);
      renderer.drawLine(x + 9, y + 9, x + 13, y + 9, fg);
      renderer.fillRect(x + 8, y + 8, 2, 2, fg);
      break;
    }
    case UIIcon::Settings: {
      // Three industrial fader tracks with square knobs
      renderer.drawLine(x + 1, y + 4, x + 16, y + 4, fg);
      renderer.fillRect(x + 4, y + 2, 4, 5, fg);
      renderer.drawLine(x + 1, y + 9, x + 16, y + 9, fg);
      renderer.fillRect(x + 11, y + 7, 4, 5, fg);
      renderer.drawLine(x + 1, y + 14, x + 16, y + 14, fg);
      renderer.fillRect(x + 6, y + 12, 4, 5, fg);
      break;
    }
    case UIIcon::Transfer: {
      // Opposing horizontal transfer arrows
      renderer.drawLine(x + 2, y + 6, x + 15, y + 6, fg);
      renderer.drawLine(x + 12, y + 3, x + 15, y + 6, fg);
      renderer.drawLine(x + 12, y + 9, x + 15, y + 6, fg);
      renderer.drawLine(x + 2, y + 12, x + 15, y + 12, fg);
      renderer.drawLine(x + 5, y + 9, x + 2, y + 12, fg);
      renderer.drawLine(x + 5, y + 15, x + 2, y + 12, fg);
      break;
    }
    case UIIcon::Library: {
      // Three vertical spines resting on a base shelf rule
      renderer.drawRect(x + 2, y + 2, 4, 12, fg);
      renderer.drawRect(x + 7, y + 4, 4, 10, fg);
      renderer.drawRect(x + 12, y + 2, 4, 12, fg);
      renderer.fillRect(x + 1, y + 15, 16, 2, fg);
      break;
    }
    case UIIcon::Wifi: {
      // Three stepped signal bars + base indicator
      renderer.fillRect(x + 8, y + 13, 2, 3, fg);
      renderer.drawLine(x + 5, y + 10, x + 12, y + 10, fg);
      renderer.drawLine(x + 3, y + 7, x + 14, y + 7, fg);
      renderer.drawLine(x + 1, y + 4, x + 16, y + 4, fg);
      renderer.drawPixel(x + 1, y + 5, fg);
      renderer.drawPixel(x + 16, y + 5, fg);
      renderer.drawPixel(x + 3, y + 8, fg);
      renderer.drawPixel(x + 14, y + 8, fg);
      break;
    }
    case UIIcon::Hotspot: {
      // Central broadcast node flanked by twin brackets
      renderer.fillRect(x + 8, y + 7, 2, 4, fg);
      renderer.drawLine(x + 5, y + 5, x + 5, y + 12, fg);
      renderer.drawLine(x + 12, y + 5, x + 12, y + 12, fg);
      renderer.drawLine(x + 2, y + 3, x + 2, y + 14, fg);
      renderer.drawLine(x + 15, y + 3, x + 15, y + 14, fg);
      break;
    }
    case UIIcon::Calendar: {
      // Grid box with solid header band and binding posts
      renderer.drawRect(x + 2, y + 3, 14, 13, fg);
      renderer.fillRect(x + 2, y + 3, 14, 4, fg);
      renderer.drawLine(x + 5, y + 1, x + 5, y + 3, fg);
      renderer.drawLine(x + 12, y + 1, x + 12, y + 3, fg);
      renderer.fillRect(x + 5, y + 9, 2, 2, fg);
      renderer.fillRect(x + 10, y + 9, 2, 2, fg);
      renderer.fillRect(x + 5, y + 12, 2, 2, fg);
      renderer.fillRect(x + 10, y + 12, 2, 2, fg);
      break;
    }
    case UIIcon::Bookmark: {
      // Sharp pennant with bottom notch
      renderer.drawLine(x + 4, y + 2, x + 13, y + 2, fg);
      renderer.drawLine(x + 4, y + 2, x + 4, y + 16, fg);
      renderer.drawLine(x + 13, y + 2, x + 13, y + 16, fg);
      renderer.drawLine(x + 4, y + 16, x + 8, y + 12, fg);
      renderer.drawLine(x + 9, y + 12, x + 13, y + 16, fg);
      break;
    }
    case UIIcon::None:
    default:
      break;
  }
}

void drawChevronRight(const GfxRenderer& renderer, const int x, const int centerY, const bool fg) {
  constexpr int half = 4;
  for (int i = 0; i <= half; ++i) {
    renderer.drawPixel(x + i, centerY - half + i, fg);
    renderer.drawPixel(x + i + 1, centerY - half + i, fg);
    renderer.drawPixel(x + i, centerY + half - i, fg);
    renderer.drawPixel(x + i + 1, centerY + half - i, fg);
  }
}

void drawChevronLeft(const GfxRenderer& renderer, const int x, const int centerY, const bool fg) {
  constexpr int half = 4;
  for (int i = 0; i <= half; ++i) {
    renderer.drawPixel(x + half - i, centerY - half + i, fg);
    renderer.drawPixel(x + half - i + 1, centerY - half + i, fg);
    renderer.drawPixel(x + half - i, centerY + half - i, fg);
    renderer.drawPixel(x + half - i + 1, centerY + half - i, fg);
  }
}

std::vector<std::string> wrapTextLines(const GfxRenderer& renderer, const int fontId, const EpdFontFamily::Style style,
                                       const std::string& text, const int maxWidth, const int maxLines) {
  std::vector<std::string> lines;
  if (text.empty() || maxWidth <= 0 || maxLines <= 0) {
    return lines;
  }

  size_t pos = 0;
  const size_t len = text.size();
  while (pos < len && static_cast<int>(lines.size()) < maxLines) {
    while (pos < len && text[pos] == ' ') {
      ++pos;
    }
    if (pos >= len) {
      break;
    }

    const bool isLastLine = (static_cast<int>(lines.size()) == maxLines - 1);
    if (isLastLine) {
      const std::string rest = text.substr(pos);
      lines.push_back(renderer.truncatedText(fontId, rest.c_str(), maxWidth, style));
      break;
    }

    std::string current;
    size_t scan = pos;
    while (scan < len) {
      size_t wordEnd = text.find(' ', scan);
      if (wordEnd == std::string::npos) {
        wordEnd = len;
      }
      const std::string word = text.substr(scan, wordEnd - scan);
      const std::string candidate = current.empty() ? word : (current + " " + word);
      if (renderer.getTextWidth(fontId, candidate.c_str(), style) <= maxWidth) {
        current = candidate;
        scan = wordEnd;
        while (scan < len && text[scan] == ' ') {
          ++scan;
        }
      } else {
        if (current.empty()) {
          current = renderer.truncatedText(fontId, word.c_str(), maxWidth, style);
          scan = wordEnd;
          while (scan < len && text[scan] == ' ') {
            ++scan;
          }
        }
        break;
      }
    }
    lines.push_back(current);
    pos = scan;
  }

  return lines;
}

bool drawCoverBitmap(const GfxRenderer& renderer, const std::string& coverBmpPath, const int thumbHeight,
                     const Rect& well) {
  if (coverBmpPath.empty() || well.width <= 0 || well.height <= 0) {
    return false;
  }
  const std::string path = UITheme::getCoverThumbPath(coverBmpPath, thumbHeight);
  HalFile file;
  if (!Storage.openFileForRead("HOME", path, file)) {
    return false;
  }
  bool drawn = false;
  Bitmap bitmap(file);
  if (bitmap.parseHeaders() == BmpReaderError::Ok) {
    const float imgW = static_cast<float>(bitmap.getWidth());
    const float imgH = static_cast<float>(bitmap.getHeight());
    if (imgW > 0.0f && imgH > 0.0f) {
      const float ratio = imgW / imgH;
      const float wellRatio = static_cast<float>(well.width) / static_cast<float>(well.height);
      const float cropX = std::max(0.0f, 1.0f - (wellRatio / ratio));
      renderer.drawBitmap(bitmap, well.x, well.y, well.width, well.height, cropX);
      drawn = true;
    }
  }
  file.close();
  return drawn;
}

// A cover is a physical object: 1px frame plus a solid offset shadow, the one depth cue
// that stays crisp on a 1-bit panel. Selection replaces the hairline with a heavy frame.
void drawCoverChrome(const GfxRenderer& renderer, const Rect& well, const bool selected, const int shadow) {
  renderer.drawRect(well.x, well.y, well.width, well.height, true);
  renderer.fillRect(well.x + shadow, well.y + well.height, well.width, shadow, true);
  renderer.fillRect(well.x + well.width, well.y + shadow, shadow, well.height, true);
  if (selected) {
    renderer.drawRect(well.x - 4, well.y - 4, well.width + 8 + shadow, well.height + 8 + shadow, 2, true);
  }
}

// The book's Pokémon (its current evolution stage) on a white plate tucked into the cover's
// bottom-right corner. Only when a party is set up and the sprite is already on the SD card:
// the render path never touches the network.
void drawPokemonBadge(const GfxRenderer& renderer, const RecentBook& book, const Rect& well, const int spriteSize) {
  if (!core::FeatureModules::hasCapability(core::Capability::PokemonParty) || book.path.empty() ||
      book.path.rfind("opds://", 0) == 0) {
    return;
  }
  const PokemonAssignment assignment = PokemonProgress::loadForBook(book.path);
  if (!assignment.valid) {
    return;
  }
  BookProgressDataStore::ProgressData progress{};
  const float percent = BookProgressDataStore::loadProgress(book.path, progress) ? progress.percent : 0.0f;
  const int speciesId = PokemonProgress::activeSpeciesId(assignment, PokemonProgress::levelForPercent(percent));
  if (speciesId <= 0 || !PokemonSpriteCache::isCached(speciesId)) {
    return;
  }
  const std::string path = PokemonSpriteCache::spritePath(speciesId);
  HalFile file;
  if (path.empty() || !Storage.openFileForRead("HOME", path, file)) {
    return;
  }
  Bitmap bitmap(file);
  if (bitmap.parseHeaders() == BmpReaderError::Ok && bitmap.is1Bit()) {
    constexpr int kPlatePad = 2;
    const int plate = spriteSize + kPlatePad * 2;
    const int px = well.x + well.width - plate - 3;
    const int py = well.y + well.height - plate - 3;
    if (px > well.x && py > well.y) {
      renderer.fillRect(px, py, plate, plate, false);
      renderer.drawRect(px, py, plate, plate, true);
      // PokeAPI sprites sit in a 96px box with wide transparent margins: crop 15% per side so the
      // creature itself fills the plate (64px hero badge is then ~1:1, no resampling mush).
      constexpr float kSpriteCrop = 0.3f;
      renderer.drawBitmap1Bit(bitmap, px + kPlatePad, py + kPlatePad, spriteSize, spriteSize, kSpriteCrop, kSpriteCrop);
    }
  }
  file.close();
}

// Architectural monograph cover for books without cover art: white paper face,
// solid left spine band with 1px white hinge groove, index stamp, and ruled lines.
void drawMonographCover(const GfxRenderer& renderer, const Rect& well, const std::string& title, const int indexNumber,
                        const bool isHero) {
  renderer.fillRect(well.x, well.y, well.width, well.height, false);
  renderer.drawRect(well.x, well.y, well.width, well.height, true);

  const int spineW = isHero ? 12 : 7;
  renderer.fillRect(well.x, well.y, spineW, well.height, true);
  renderer.drawLine(well.x + spineW - 3, well.y + 1, well.x + spineW - 3, well.y + well.height - 2, false);

  const int faceX = well.x + spineW + (isHero ? 10 : 6);
  const int faceW = well.width - spineW - (isHero ? 18 : 10);
  if (faceW <= 12) {
    return;
  }

  if (isHero) {
    char idxBuf[8];
    std::snprintf(idxBuf, sizeof(idxBuf), "%02d", indexNumber);
    renderer.drawText(SMALL_FONT_ID, faceX, well.y + 10, idxBuf, true, EpdFontFamily::BOLD);
    const int ruleY = well.y + 10 + renderer.getLineHeight(SMALL_FONT_ID) + 4;
    renderer.drawLine(faceX, ruleY, faceX + faceW, ruleY, true);
    const auto titleLines = wrapTextLines(renderer, UI_10_FONT_ID, EpdFontFamily::BOLD, title, faceW, 4);
    const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
    int ty = ruleY + 12;
    for (const auto& line : titleLines) {
      if (ty + lineH > well.y + well.height - 22) break;
      renderer.drawText(UI_10_FONT_ID, faceX, ty, line.c_str(), true, EpdFontFamily::BOLD);
      ty += lineH + 2;
    }
    renderer.drawLine(faceX, well.y + well.height - 14, faceX + faceW, well.y + well.height - 14, true);
    renderer.fillRect(faceX, well.y + well.height - 10, 18, 2, true);
  } else {
    // Clean architectural monograph face: top folio rule, bold monogram, paired footer rules
    const int topRuleY = well.y + 10;
    renderer.drawLine(faceX, topRuleY, faceX + faceW, topRuleY, true);
    std::string mono;
    for (const char ch : title) {
      if (std::isalnum(static_cast<unsigned char>(ch))) {
        mono.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
        if (mono.size() >= 2) break;
      }
    }
    if (!mono.empty()) {
      const int monoW = renderer.getTextWidth(UI_12_FONT_ID, mono.c_str(), EpdFontFamily::BOLD);
      const int monoH = renderer.getLineHeight(UI_12_FONT_ID);
      const int monoX = faceX + std::max(0, (faceW - monoW) / 2);
      const int monoY = topRuleY + std::max(6, (well.height - 26 - monoH) / 2);
      renderer.drawText(UI_12_FONT_ID, monoX, monoY, mono.c_str(), true, EpdFontFamily::BOLD);
    }
    const int footY = well.y + well.height - 13;
    renderer.drawLine(faceX, footY, faceX + faceW, footY, true);
    renderer.drawLine(faceX, footY + 4, faceX + faceW * 2 / 3, footY + 4, true);
  }
}

void drawElevatedFrame(const GfxRenderer& renderer, const int x, const int y, const int w, const int h) {
  // Pure 1-bit offset drop shadow (bottom and right)
  renderer.fillRect(x + kShadowOffset, y + h, w, kShadowOffset, true);
  renderer.fillRect(x + w, y + kShadowOffset, kShadowOffset, h, true);
  // Crisp white halo separating frame from underlying page ink
  renderer.drawRect(x - 1, y - 1, w + 2, h + 2, false);
  // Solid 2px architectural black outer frame + crisp white paper interior
  renderer.fillRect(x, y, w, h, true);
  renderer.fillRect(x + 2, y + 2, w - 4, h - 4, false);
}

void drawEmptyMonographCard(const GfxRenderer& renderer, const Rect& area) {
  const int cardX = area.x + kPad;
  const int cardW = area.width - kPad * 2;
  const int cardH = std::max(180, std::min(area.height - 24, 340));
  const int cardY = area.y + std::max(12, (area.height - cardH) / 2);

  renderer.fillRect(cardX, cardY, cardW, cardH, false);
  renderer.drawRect(cardX, cardY, cardW, cardH, true);
  // Corner registration ticks (architectural blueprint corners)
  constexpr int tick = 8;
  renderer.fillRect(cardX, cardY, tick, 2, true);
  renderer.fillRect(cardX, cardY, 2, tick, true);
  renderer.fillRect(cardX + cardW - tick, cardY, tick, 2, true);
  renderer.fillRect(cardX + cardW - 2, cardY, 2, tick, true);
  renderer.fillRect(cardX, cardY + cardH - 2, tick, 2, true);
  renderer.fillRect(cardX, cardY + cardH - tick, 2, tick, true);
  renderer.fillRect(cardX + cardW - tick, cardY + cardH - 2, tick, 2, true);
  renderer.fillRect(cardX + cardW - 2, cardY + cardH - tick, 2, tick, true);

  // Geometric open-book diagram centered in upper half
  const int cx = cardX + cardW / 2;
  const int diagY = cardY + std::max(28, (cardH - 168) / 2);
  constexpr int halfW = 46;
  constexpr int bookH = 58;
  renderer.drawRect(cx - halfW, diagY, halfW, bookH, true);
  renderer.drawRect(cx, diagY, halfW, bookH, true);
  renderer.fillRect(cx - 1, diagY, 3, bookH, true);
  // Inner folio lines on left & right pages
  for (int row = 0; row < 4; ++row) {
    const int ly = diagY + 14 + row * 10;
    renderer.drawLine(cx - halfW + 9, ly, cx - 9, ly, true);
    renderer.drawLine(cx + 9, ly, cx + halfW - (row == 3 ? 18 : 9), ly, true);
  }
  // Base deck rule under open book
  renderer.drawLine(cx - halfW - 10, diagY + bookH + 4, cx + halfW + 10, diagY + bookH + 4, true);

  // Accent bar + factual heading & subtitle
  const int ruleY = diagY + bookH + 22;
  renderer.fillRect(cx - 16, ruleY, 32, 2, true);

  const char* heading = tr(STR_NO_OPEN_BOOK);
  const int headW = renderer.getTextWidth(UI_12_FONT_ID, heading, EpdFontFamily::BOLD);
  const int headY = ruleY + 14;
  renderer.drawText(UI_12_FONT_ID, cx - headW / 2, headY, heading, true, EpdFontFamily::BOLD);

  const char* sub = tr(STR_START_READING);
  const int subW = renderer.getTextWidth(UI_10_FONT_ID, sub, EpdFontFamily::REGULAR);
  const int subY = headY + renderer.getLineHeight(UI_12_FONT_ID) + 6;
  renderer.drawText(UI_10_FONT_ID, cx - subW / 2, subY, sub, true, EpdFontFamily::REGULAR);
}

void drawSharpBatteryOutline(const GfxRenderer& renderer, const int x, const int y, const int w, const int h) {
  // Sharp 90-degree industrial battery housing + 2px positive terminal nub
  const int bodyW = std::max(8, w - 2);
  renderer.drawRect(x, y, bodyW, h, true);
  const int nubH = std::max(4, h - 6);
  const int nubY = y + (h - nubH) / 2;
  renderer.fillRect(x + bodyW, nubY, 2, nubH, true);
}

void drawCompactScrollBar(const GfxRenderer& renderer, const Rect& area, const int currentPage, const int totalPages) {
  if (totalPages <= 1) {
    return;
  }
  const int trackX = area.x + area.width - MadeInALabMetrics::values.scrollBarRightOffset - 1;
  const int trackTop = area.y + 4;
  const int trackH = std::max(24, area.height - 8);
  renderer.drawLine(trackX, trackTop, trackX, trackTop + trackH, true);

  const int thumbH = std::max(18, trackH / totalPages);
  const int maxOffset = std::max(0, trackH - thumbH);
  const int thumbY = trackTop + (maxOffset * currentPage) / (totalPages - 1);
  renderer.fillRect(trackX - MadeInALabMetrics::values.scrollBarWidth + 1, thumbY,
                    MadeInALabMetrics::values.scrollBarWidth, thumbH, true);
}

}  // namespace

void MadeInALabTheme::fillBatteryIcon(const GfxRenderer& renderer, Rect rect, uint16_t percentage) const {
  const bool charging = gpio.isUsbConnected();
  const int bodyW = std::max(8, rect.width - 2);
  const int innerX = rect.x + 2;
  const int innerY = rect.y + 2;
  const int innerW = bodyW - 4;
  const int innerH = rect.height - 4;
  if (innerW <= 0 || innerH <= 0) {
    return;
  }

  if (charging) {
    renderer.fillRect(innerX, innerY, innerW, innerH, true);
    drawBatteryLightningBolt(renderer, innerX + std::max(0, (innerW - 6) / 2), innerY);
    return;
  }

  // Four discrete architectural segments (25% steps)
  constexpr int kSegments = 4;
  constexpr int kGap = 1;
  const int segW = std::max(1, (innerW - kGap * (kSegments - 1)) / kSegments);
  const int litSegments = (percentage > 87)   ? 4
                          : (percentage > 62) ? 3
                          : (percentage > 37) ? 2
                          : (percentage > 10) ? 1
                                              : 0;
  for (int i = 0; i < litSegments; ++i) {
    const int sx = innerX + i * (segW + kGap);
    const int drawW = (i == kSegments - 1) ? std::max(1, innerX + innerW - sx) : segW;
    renderer.fillRect(sx, innerY, drawW, innerH, true);
  }
}

void MadeInALabTheme::drawBatteryLeft(const GfxRenderer& renderer, Rect rect, const bool showPercentage) const {
  const uint16_t percentage = powerManager.getBatteryPercentage();
  drawSharpBatteryOutline(renderer, rect.x, rect.y, rect.width, rect.height);
  fillBatteryIcon(renderer, rect, percentage);
  if (showPercentage) {
    const std::string pct = std::to_string(percentage) + "%";
    const int textY = rect.y + (rect.height - renderer.getTextHeight(SMALL_FONT_ID)) / 2;
    renderer.drawText(SMALL_FONT_ID, rect.x + rect.width + batteryPercentSpacing + 1, textY, pct.c_str(), true);
  }
}

void MadeInALabTheme::drawBatteryRight(const GfxRenderer& renderer, Rect rect, const bool showPercentage,
                                       const int textY) const {
  const uint16_t percentage = powerManager.getBatteryPercentage();
  if (showPercentage) {
    const std::string pct = std::to_string(percentage) + "%";
    const int pctW = renderer.getTextWidth(SMALL_FONT_ID, pct.c_str());
    const int drawTextY = textY >= 0 ? textY : rect.y + (rect.height - renderer.getLineHeight(SMALL_FONT_ID)) / 2;
    renderer.drawText(SMALL_FONT_ID, rect.x - pctW - batteryPercentSpacing - 1, drawTextY, pct.c_str(), true);
  }
  drawSharpBatteryOutline(renderer, rect.x, rect.y, rect.width, rect.height);
  fillBatteryIcon(renderer, rect, percentage);
}

void MadeInALabTheme::drawProgressBar(const GfxRenderer& renderer, Rect rect, const size_t current,
                                      const size_t total) const {
  if (total == 0 || rect.width <= 4 || rect.height <= 4) {
    return;
  }
  const int percent = std::min(100, static_cast<int>((static_cast<uint64_t>(current) * 100) / total));

  renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);
  renderer.drawRect(rect.x, rect.y, rect.width, rect.height, true);

  const int innerW = rect.width - 4;
  const int fillW = (innerW * percent) / 100;
  if (fillW > 0) {
    renderer.fillRect(rect.x + 2, rect.y + 2, fillW, rect.height - 4, true);
  }

  // Quarter-scale registration ticks along top edge
  for (int q = 1; q <= 3; ++q) {
    const int tx = rect.x + (rect.width * q) / 4;
    const bool overFill = (tx < rect.x + 2 + fillW);
    renderer.drawLine(tx, rect.y + 1, tx, rect.y + 3, !overFill);
  }

  const std::string pctText = std::to_string(percent) + "%";
  const int pctW = renderer.getTextWidth(SMALL_FONT_ID, pctText.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(SMALL_FONT_ID, rect.x + (rect.width - pctW) / 2, rect.y + rect.height + 6, pctText.c_str(), true,
                    EpdFontFamily::BOLD);
}

void MadeInALabTheme::drawHeader(const GfxRenderer& renderer, Rect rect, const char* title,
                                 const char* subtitle) const {
  renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);

  const int contentW = rect.width - kPad * 2;
  int maxTitleW = (title != nullptr) ? renderer.getTextWidth(UI_12_FONT_ID, title, EpdFontFamily::BOLD) : 0;
  int maxSubW = (subtitle != nullptr) ? renderer.getTextWidth(SMALL_FONT_ID, subtitle, EpdFontFamily::REGULAR) : 0;

  constexpr int minGap = 12;
  if (title != nullptr && subtitle != nullptr && maxTitleW + maxSubW + minGap > contentW) {
    const int avail = std::max(0, contentW - minGap);
    if (maxTitleW > avail / 2 && maxSubW > avail / 2) {
      maxTitleW = avail / 2;
      maxSubW = avail - maxTitleW;
    } else if (maxTitleW > maxSubW) {
      maxTitleW = std::max(0, avail - maxSubW);
    } else {
      maxSubW = std::max(0, avail - maxTitleW);
    }
  } else {
    maxTitleW = std::min(maxTitleW, contentW);
    maxSubW = std::min(maxSubW, contentW);
  }

  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int titleY = rect.y + std::max(2, (rect.height - 2 - titleH) / 2);

  if (title != nullptr && title[0] != '\0') {
    const std::string truncTitle = renderer.truncatedText(UI_12_FONT_ID, title, maxTitleW, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, rect.x + kPad, titleY, truncTitle.c_str(), true, EpdFontFamily::BOLD);
  }

  if (subtitle != nullptr && subtitle[0] != '\0') {
    const std::string truncSub = renderer.truncatedText(SMALL_FONT_ID, subtitle, maxSubW, EpdFontFamily::REGULAR);
    const int subW = renderer.getTextWidth(SMALL_FONT_ID, truncSub.c_str(), EpdFontFamily::REGULAR);
    const int subH = renderer.getLineHeight(SMALL_FONT_ID);
    const int subY = titleY + std::max(0, titleH - subH - 1);
    renderer.drawText(SMALL_FONT_ID, rect.x + rect.width - kPad - subW, subY, truncSub.c_str(), true,
                      EpdFontFamily::REGULAR);
  }

  // Crisp 2px structural rule anchoring the header
  renderer.fillRect(rect.x, rect.y + rect.height - 2, rect.width, 2, true);
}

void MadeInALabTheme::drawSubHeader(const GfxRenderer& renderer, Rect rect, const char* label,
                                    const char* rightLabel) const {
  renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);

  const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
  const int textY = rect.y + std::max(0, (rect.height - lineH) / 2);
  const int leftX = rect.x + kPad;
  int rightEdge = rect.x + rect.width - kPad;

  if (rightLabel != nullptr && rightLabel[0] != '\0') {
    const std::string truncRight =
        renderer.truncatedText(SMALL_FONT_ID, rightLabel, std::min(kMaxListValueWidth, rect.width / 2));
    const int rightW = renderer.getTextWidth(SMALL_FONT_ID, truncRight.c_str());
    renderer.drawText(SMALL_FONT_ID, rightEdge - rightW, textY, truncRight.c_str(), true);
    rightEdge -= rightW + 10;
  }

  // 4x10 solid architectural index square
  const int sqY = rect.y + std::max(0, (rect.height - 10) / 2);
  renderer.fillRect(leftX, sqY, 4, 10, true);

  int ruleStartX = leftX + 10;
  if (label != nullptr && label[0] != '\0') {
    const int maxLabelW = std::max(0, rightEdge - ruleStartX);
    const std::string truncLabel = renderer.truncatedText(SMALL_FONT_ID, label, maxLabelW, EpdFontFamily::BOLD);
    renderer.drawText(SMALL_FONT_ID, ruleStartX, textY, truncLabel.c_str(), true, EpdFontFamily::BOLD);
    ruleStartX += renderer.getTextWidth(SMALL_FONT_ID, truncLabel.c_str(), EpdFontFamily::BOLD) + 8;
  }

  if (ruleStartX < rightEdge) {
    const int midY = rect.y + rect.height / 2;
    renderer.drawLine(ruleStartX, midY, rightEdge, midY, true);
  }
}

void MadeInALabTheme::drawTabBar(const GfxRenderer& renderer, Rect rect, const std::vector<TabInfo>& tabs,
                                 const bool selected) const {
  renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);
  if (tabs.empty()) {
    renderer.drawLine(rect.x, rect.y + rect.height - 1, rect.x + rect.width - 1, rect.y + rect.height - 1, true);
    return;
  }

  constexpr int tabPadX = 11;
  const int barX = rect.x + kPad;
  const int barW = rect.width - kPad * 2;
  const int tabCount = static_cast<int>(tabs.size());

  std::vector<int> tabWidths(tabCount);
  int activeIdx = 0;
  int totalW = 0;
  for (int i = 0; i < tabCount; ++i) {
    if (tabs[i].selected) activeIdx = i;
    const int labelW = renderer.getTextWidth(UI_10_FONT_ID, tabs[i].label, EpdFontFamily::BOLD);
    tabWidths[i] = labelW + tabPadX * 2;
    totalW += tabWidths[i];
  }

  int startIdx = 0;
  int endIdx = tabCount;
  bool overflowLeft = false;
  bool overflowRight = false;

  if (totalW > barW) {
    constexpr int arrowReserve = 16;
    const int windowW = std::max(60, barW - arrowReserve * 2);
    startIdx = activeIdx;
    endIdx = activeIdx + 1;
    int usedW = tabWidths[activeIdx];
    while (true) {
      bool grew = false;
      if (endIdx < tabCount && usedW + tabWidths[endIdx] <= windowW) {
        usedW += tabWidths[endIdx++];
        grew = true;
      }
      if (startIdx > 0 && usedW + tabWidths[startIdx - 1] <= windowW) {
        usedW += tabWidths[--startIdx];
        grew = true;
      }
      if (!grew) break;
    }
    overflowLeft = (startIdx > 0);
    overflowRight = (endIdx < tabCount);
  }

  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int textY = rect.y + std::max(0, (rect.height - 2 - lineH) / 2);
  int curX = barX + (overflowLeft ? 14 : 0);

  if (overflowLeft) {
    drawChevronLeft(renderer, barX, rect.y + rect.height / 2, true);
  }

  for (int i = startIdx; i < endIdx; ++i) {
    const int w = tabWidths[i];
    const bool isActive = tabs[i].selected;

    if (isActive && selected) {
      // Tab bar has focus: full inverted ink block
      renderer.fillRect(curX, rect.y + 3, w, rect.height - 6, true);
      const int labelW = renderer.getTextWidth(UI_10_FONT_ID, tabs[i].label, EpdFontFamily::BOLD);
      renderer.drawText(UI_10_FONT_ID, curX + (w - labelW) / 2, textY, tabs[i].label, false, EpdFontFamily::BOLD);
    } else if (isActive) {
      // Focus is in list below: bold black label anchored by 3px bottom bar
      const int labelW = renderer.getTextWidth(UI_10_FONT_ID, tabs[i].label, EpdFontFamily::BOLD);
      renderer.drawText(UI_10_FONT_ID, curX + (w - labelW) / 2, textY, tabs[i].label, true, EpdFontFamily::BOLD);
      renderer.fillRect(curX + 2, rect.y + rect.height - 4, w - 4, 3, true);
    } else {
      const int labelW = renderer.getTextWidth(UI_10_FONT_ID, tabs[i].label, EpdFontFamily::REGULAR);
      renderer.drawText(UI_10_FONT_ID, curX + (w - labelW) / 2, textY, tabs[i].label, true, EpdFontFamily::REGULAR);
    }

    if (i + 1 < endIdx && !(isActive && selected) && !(tabs[i + 1].selected && selected)) {
      renderer.drawLine(curX + w, rect.y + 10, curX + w, rect.y + rect.height - 11, true);
    }
    curX += w;
  }

  if (overflowRight) {
    drawChevronRight(renderer, barX + barW - 7, rect.y + rect.height / 2, true);
  }

  renderer.drawLine(rect.x, rect.y + rect.height - 1, rect.x + rect.width - 1, rect.y + rect.height - 1, true);
}

int MadeInALabTheme::getListPageItems(const int contentHeight, const bool hasSubtitle) const {
  const int rowH =
      hasSubtitle ? MadeInALabMetrics::values.listWithSubtitleRowHeight : MadeInALabMetrics::values.listRowHeight;
  return std::max(1, contentHeight / rowH);
}

void MadeInALabTheme::drawList(const GfxRenderer& renderer, Rect rect, const int itemCount, const int selectedIndex,
                               const std::function<std::string(int index)>& rowTitle,
                               const std::function<std::string(int index)>& rowSubtitle,
                               const std::function<UIIcon(int index)>& rowIcon,
                               const std::function<std::string(int index)>& rowValue, const bool highlightValue,
                               const std::function<bool(int index)>& rowDimmed,
                               const std::function<bool(int index)>& isHeader) const {
  if (itemCount <= 0) {
    return;
  }

  const bool hasSubtitle = (rowSubtitle != nullptr);
  const int rowH =
      hasSubtitle ? MadeInALabMetrics::values.listWithSubtitleRowHeight : MadeInALabMetrics::values.listRowHeight;
  const int pageItems = getListPageItems(rect.height, hasSubtitle);
  const int totalPages = (itemCount + pageItems - 1) / pageItems;
  const int safeSelected = (selectedIndex >= 0 && selectedIndex < itemCount) ? selectedIndex : 0;
  const int currentPage = safeSelected / pageItems;
  const int pageStart = currentPage * pageItems;
  const int pageEnd = std::min(itemCount, pageStart + pageItems);

  const int scrollReserve =
      (totalPages > 1) ? (MadeInALabMetrics::values.scrollBarWidth + MadeInALabMetrics::values.scrollBarRightOffset + 4)
                       : 0;
  const int rowX = rect.x + kPad;
  const int rowW = rect.width - kPad * 2 - scrollReserve;

  auto isRowSectionHeader = [&](const int idx) {
    if (isHeader != nullptr) {
      return isHeader(idx);
    }
    if (rowDimmed != nullptr && rowDimmed(idx) && !hasSubtitle && rowIcon == nullptr &&
        (rowValue == nullptr || rowValue(idx).empty())) {
      return true;
    }
    return false;
  };

  // Measure whether section header top padding would push the last row past rect bottom
  int extraHeaderSpace = 0;
  for (int i = pageStart + 1; i < pageEnd; ++i) {
    if (isRowSectionHeader(i)) extraHeaderSpace += kSectionHeaderTopGap;
  }
  const int baseContentH = (pageEnd - pageStart) * rowH;
  const int headerTopPad = (baseContentH + extraHeaderSpace <= rect.height) ? kSectionHeaderTopGap : 0;

  int currentY = rect.y;
  for (int i = pageStart; i < pageEnd; ++i) {
    const bool isSecHeader = isRowSectionHeader(i);
    if (i > pageStart && isSecHeader) {
      currentY += headerTopPad;
    }
    const int itemY = currentY;
    currentY += rowH;

    if (isSecHeader) {
      std::string heading = rowTitle(i);
      std::transform(heading.begin(), heading.end(), heading.begin(),
                     [](const unsigned char c) { return static_cast<char>(std::toupper(c)); });
      const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
      const int textY = itemY + std::max(0, (rowH - lineH) / 2) + 2;
      const int sqY = textY + std::max(0, (lineH - 8) / 2);

      // Architectural section marker: 4x8 solid block + bold uppercase label + 1px rule
      renderer.fillRect(rowX, sqY, 4, 8, true);
      const std::string truncHeading =
          renderer.truncatedText(SMALL_FONT_ID, heading.c_str(), std::max(0, rowW - 14), EpdFontFamily::BOLD);
      renderer.drawText(SMALL_FONT_ID, rowX + 10, textY, truncHeading.c_str(), true, EpdFontFamily::BOLD);
      const int labelEnd =
          rowX + 10 + renderer.getTextWidth(SMALL_FONT_ID, truncHeading.c_str(), EpdFontFamily::BOLD) + 8;
      if (labelEnd < rowX + rowW) {
        const int ruleY = textY + lineH / 2;
        renderer.drawLine(labelEnd, ruleY, rowX + rowW - 1, ruleY, true);
      }
      continue;
    }

    const bool selected = (i == selectedIndex);
    const bool dimmed = (!selected && rowDimmed != nullptr && rowDimmed(i));
    const bool fg = !selected;

    if (selected) {
      renderer.fillRect(rowX, itemY + 1, rowW, rowH - 2, true);
      // 3px white inner mechanical detent rail on the left edge
      renderer.fillRect(rowX + 4, itemY + 7, kDetentWidth, rowH - 14, false);
    } else if (i + 1 < pageEnd && !isRowSectionHeader(i + 1) && (i + 1) != selectedIndex) {
      // Subtle ruled ledger divider between unselected rows
      renderer.drawLine(rowX, itemY + rowH - 1, rowX + rowW - 1, itemY + rowH - 1, true);
    }

    int textX = rowX + (selected ? 14 : 6);
    int rightLimit = rowX + rowW - 10;

    if (rowIcon != nullptr) {
      const UIIcon icon = rowIcon(i);
      if (icon != UIIcon::None) {
        const int iconY = itemY + (rowH - kIconSize) / 2;
        drawGeometricIcon(renderer, icon, textX, iconY, fg);
        textX += kIconSize + 10;
      }
    }

    std::string valueText;
    if (rowValue != nullptr) {
      valueText = rowValue(i);
    }

    if (!valueText.empty()) {
      const EpdFontFamily::Style valStyle = (selected || highlightValue) ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
      const int maxValW = std::min(kMaxListValueWidth, std::max(40, (rightLimit - textX) / 2));
      const std::string truncVal = renderer.truncatedText(UI_10_FONT_ID, valueText.c_str(), maxValW, valStyle);
      const int valW = renderer.getTextWidth(UI_10_FONT_ID, truncVal.c_str(), valStyle);
      const int valH = renderer.getLineHeight(UI_10_FONT_ID);
      const int valY = itemY + (rowH - valH) / 2;

      if (selected && highlightValue) {
        // Crisp white-bordered rectangular value badge inside the inverted row
        constexpr int bxPad = 8;
        const int boxW = valW + bxPad * 2;
        const int boxH = std::min(rowH - 8, valH + 6);
        const int boxX = rightLimit - boxW;
        const int boxY = itemY + (rowH - boxH) / 2;
        renderer.drawRect(boxX, boxY, boxW, boxH, false);
        renderer.drawText(UI_10_FONT_ID, boxX + bxPad, itemY + (rowH - valH) / 2, truncVal.c_str(), false, valStyle);
        rightLimit = boxX - 10;
      } else {
        renderer.drawText(UI_10_FONT_ID, rightLimit - valW, valY, truncVal.c_str(), fg, valStyle);
        rightLimit -= valW + 12;
      }
    }

    const int availTextW = std::max(0, rightLimit - textX);
    const std::string rawTitle = rowTitle(i);
    const EpdFontFamily::Style titleStyle = selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const std::string truncTitle = renderer.truncatedText(UI_10_FONT_ID, rawTitle.c_str(), availTextW, titleStyle);
    const int titleH = renderer.getLineHeight(UI_10_FONT_ID);

    if (hasSubtitle) {
      const std::string rawSub = rowSubtitle(i);
      const int subH = renderer.getLineHeight(SMALL_FONT_ID);
      if (!rawSub.empty()) {
        const int blockH = titleH + 3 + subH;
        const int titleY = itemY + std::max(2, (rowH - blockH) / 2);
        const EpdFontFamily::Style subRowTitleStyle = EpdFontFamily::BOLD;
        const std::string truncSubTitle =
            renderer.truncatedText(UI_10_FONT_ID, rawTitle.c_str(), availTextW, subRowTitleStyle);
        renderer.drawText(UI_10_FONT_ID, textX, titleY, truncSubTitle.c_str(), fg, subRowTitleStyle);
        const std::string truncSub =
            renderer.truncatedText(SMALL_FONT_ID, rawSub.c_str(), availTextW, EpdFontFamily::REGULAR);
        renderer.drawText(SMALL_FONT_ID, textX, titleY + titleH + 3, truncSub.c_str(), fg, EpdFontFamily::REGULAR);
      } else {
        renderer.drawText(UI_10_FONT_ID, textX, itemY + (rowH - titleH) / 2, truncTitle.c_str(), fg, titleStyle);
      }
    } else {
      const int titleY = itemY + (rowH - titleH) / 2;
      renderer.drawText(UI_10_FONT_ID, textX, titleY, truncTitle.c_str(), fg, titleStyle);
      if (dimmed) {
        const int drawnW = renderer.getTextWidth(UI_10_FONT_ID, truncTitle.c_str(), titleStyle);
        for (int py = titleY; py < titleY + titleH; ++py) {
          for (int px = textX; px < textX + drawnW; ++px) {
            if (((px + py) & 1) == 0) {
              renderer.drawPixel(px, py, false);
            }
          }
        }
      }
    }
  }

  drawCompactScrollBar(renderer, rect, currentPage, totalPages);
}

void MadeInALabTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                          const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                          bool& /*bufferRestored*/, const std::function<bool()>& storeCoverBuffer,
                                          const float progressPercent) const {
  int contentTop = rect.y;

  // When the global status bar is disabled (rect.y == 0), draw a compact 26px
  // top instrument strip so device name and battery stay visible without waste.
  const bool drawCompactTopStrip = (rect.y == 0);
  if (drawCompactTopStrip) {
    constexpr int stripH = 26;
    renderer.fillRect(rect.x, rect.y, rect.width, stripH, false);
    const char* devName = (std::strlen(SETTINGS.deviceName) > 0) ? SETTINGS.deviceName : tr(STR_CROSSPOINT);
    const int textY = rect.y + (stripH - renderer.getLineHeight(SMALL_FONT_ID)) / 2;
    const std::string truncDev = renderer.truncatedText(SMALL_FONT_ID, devName, rect.width / 2, EpdFontFamily::BOLD);
    renderer.drawText(SMALL_FONT_ID, rect.x + kPad, textY, truncDev.c_str(), true, EpdFontFamily::BOLD);
    const int battW = MadeInALabMetrics::values.batteryWidth;
    const int battH = MadeInALabMetrics::values.batteryHeight;
    drawBatteryRight(renderer, Rect{rect.x + rect.width - kPad - battW, rect.y + (stripH - battH) / 2, battW, battH},
                     true, textY);
    renderer.drawLine(rect.x, rect.y + stripH - 1, rect.x + rect.width - 1, rect.y + stripH - 1, true);
    contentTop = rect.y + stripH;
  }

  const Rect body{rect.x, contentTop, rect.width, std::max(0, rect.y + rect.height - contentTop)};
  if (recentBooks.empty()) {
    drawEmptyMonographCard(renderer, body);
    return;
  }

  const int bookCount = std::min(static_cast<int>(recentBooks.size()), MadeInALabMetrics::values.homeRecentBooksCount);
  const bool hasShelf = (bookCount > 1);
  const int cardX = body.x + kPad;
  const int cardW = body.width - kPad * 2;
  const int topGap = 10;
  const int shelfGap = hasShelf ? 14 : 0;
  constexpr int kShadow = 4;

  // Shelf of up to three covers (books 2..4): no boxes, the covers are the objects.
  constexpr int shelfSlots = 3;
  constexpr int colGap = 12;
  const int slotW = (cardW - colGap * (shelfSlots - 1)) / shelfSlots;
  const int smallLineH = renderer.getLineHeight(SMALL_FONT_ID);
  const int shelfCoverW = slotW * 62 / 100;
  const int shelfCoverH = shelfCoverW * 3 / 2;
  const int shelfH = hasShelf ? shelfCoverH + kShadow + 8 + smallLineH + 4 : 0;

  // The hero card takes everything else, so a single book gets a big cover instead of white space.
  const int usableH = std::max(140, body.height - topGap - 4);
  const int heroH = std::max(160, usableH - shelfH - shelfGap);
  const Rect heroRect{cardX, body.y + topGap, cardW, heroH};
  // heroCol is the full-height left column; the cover well inside it keeps a 2:3 book shape
  // (centred vertically). Wells must stay within homeCoverHeight: drawBitmap only scales down.
  const int heroColH = std::max(100, heroRect.height - 28);
  const Rect heroCol{heroRect.x + 14, heroRect.y + 12, 0, heroColH};
  const int heroCoverW = std::min(cardW / 2, heroColH * 2 / 3);
  const int heroCoverH = std::min(heroColH, heroCoverW * 3 / 2);
  const Rect heroWell{heroCol.x, heroCol.y + (heroColH - heroCoverH) / 2, heroCoverW, heroCoverH};

  const int shelfY = heroRect.y + heroRect.height + shelfGap;
  const auto shelfWell = [&](const int i) {
    const int sx = cardX + (i - 1) * (slotW + colGap);
    return Rect{sx + (slotW - shelfCoverW - kShadow) / 2, shelfY, shelfCoverW, shelfCoverH};
  };

  // Expensive pass, once per book/progress change: cover art (or the monograph face) plus the
  // Pokémon badge, then the PackBits snapshot. Cursor moves restore it and redraw chrome only.
  if (!coverRendered) {
    for (int i = 0; i < bookCount; ++i) {
      const Rect well = (i == 0) ? heroWell : shelfWell(i);
      bool drawn = false;
      if (!recentBooks[i].coverBmpPath.empty()) {
        const std::string p =
            UITheme::getCoverThumbPath(recentBooks[i].coverBmpPath, MadeInALabMetrics::values.homeCoverHeight);
        drawn = Storage.exists(p.c_str()) &&
                drawCoverBitmap(renderer, recentBooks[i].coverBmpPath, MadeInALabMetrics::values.homeCoverHeight, well);
      }
      if (!drawn) {
        drawMonographCover(renderer, well, recentBooks[i].title, i + 1, i == 0);
      }
      drawPokemonBadge(renderer, recentBooks[i], well, i == 0 ? 64 : 32);
    }
    coverBufferStored = storeCoverBuffer();
    coverRendered = coverBufferStored;
  }

  // --- Hero card (Book 0) ---
  const bool heroSelected = (selectorIndex == 0);
  if (heroSelected) {
    renderer.drawRect(heroRect.x, heroRect.y, heroRect.width, heroRect.height, 3, true);
  } else {
    renderer.drawRect(heroRect.x, heroRect.y, heroRect.width, heroRect.height, true);
  }
  drawCoverChrome(renderer, heroWell, false, kShadow);

  // Right editorial metadata column
  const int metaX = heroWell.x + heroWell.width + kShadow + 14;
  const int metaW = std::max(40, heroRect.x + heroRect.width - metaX - 14);
  int metaY = heroCol.y;

  // Index stamp: "01 / 04" (inverted black chip when focused, crisp ruled tag when unfocused)
  char indexStamp[16];
  std::snprintf(indexStamp, sizeof(indexStamp), "01 / %02d", bookCount);
  const int stampW = renderer.getTextWidth(SMALL_FONT_ID, indexStamp, EpdFontFamily::BOLD) + 12;
  const int stampH = renderer.getLineHeight(SMALL_FONT_ID) + 6;
  if (heroSelected) {
    renderer.fillRect(metaX, metaY, stampW, stampH, true);
    renderer.drawText(SMALL_FONT_ID, metaX + 6, metaY + 3, indexStamp, false, EpdFontFamily::BOLD);
  } else {
    renderer.drawRect(metaX, metaY, stampW, stampH, true);
    renderer.drawText(SMALL_FONT_ID, metaX + 6, metaY + 3, indexStamp, true, EpdFontFamily::BOLD);
  }
  if (metaX + stampW + 8 < metaX + metaW) {
    renderer.drawLine(metaX + stampW + 8, metaY + stampH / 2, metaX + metaW, metaY + stampH / 2, true);
  }
  metaY += stampH + 12;

  // Multi-line wrapped Hero Title (up to 4 lines — never chops to 10 characters)
  const int heroTitleLineH = renderer.getLineHeight(UI_12_FONT_ID);
  const int progressReserve = 34;
  const int authorReserve = recentBooks[0].author.empty() ? 0 : (renderer.getLineHeight(UI_10_FONT_ID) + 16);
  const int maxTitleH =
      std::max(heroTitleLineH, (heroCol.y + heroCol.height) - metaY - progressReserve - authorReserve);
  const int maxTitleLines = std::max(1, std::min(4, maxTitleH / (heroTitleLineH + 2)));
  const auto heroLines =
      wrapTextLines(renderer, UI_12_FONT_ID, EpdFontFamily::BOLD, recentBooks[0].title, metaW, maxTitleLines);
  for (const auto& line : heroLines) {
    renderer.drawText(UI_12_FONT_ID, metaX, metaY, line.c_str(), true, EpdFontFamily::BOLD);
    metaY += heroTitleLineH + 2;
  }

  // Short structural rule + author
  if (!recentBooks[0].author.empty() && metaY + 12 < heroCol.y + heroCol.height - 20) {
    metaY += 6;
    renderer.fillRect(metaX, metaY, 24, 2, true);
    metaY += 8;
    const int authorLineH = renderer.getLineHeight(UI_10_FONT_ID);
    const int authorLines = (metaY + authorLineH * 2 + 2 < heroCol.y + heroCol.height - progressReserve) ? 2 : 1;
    for (const auto& line :
         wrapTextLines(renderer, UI_10_FONT_ID, EpdFontFamily::REGULAR, recentBooks[0].author, metaW, authorLines)) {
      renderer.drawText(UI_10_FONT_ID, metaX, metaY, line.c_str(), true, EpdFontFamily::REGULAR);
      metaY += authorLineH + 2;
    }
  }

  // Bottom reading progress gauge inside Hero Card
  const int gaugeBottomY = heroCol.y + heroCol.height - 8;
  if (progressPercent >= 0.0f) {
    const int pct = std::max(0, std::min(100, static_cast<int>(std::lround(progressPercent))));
    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", pct);
    const int pctW = renderer.getTextWidth(SMALL_FONT_ID, pctBuf, EpdFontFamily::BOLD);
    const int pctH = renderer.getLineHeight(SMALL_FONT_ID);
    const int barW = std::max(24, metaW - pctW - 10);
    constexpr int barH = 6;
    const int barY = gaugeBottomY - barH;
    renderer.drawRect(metaX, barY, barW, barH, true);
    const int fillW = ((barW - 2) * pct) / 100;
    if (fillW > 0) {
      renderer.fillRect(metaX + 1, barY + 1, fillW, barH - 2, true);
    }
    renderer.drawText(SMALL_FONT_ID, metaX + metaW - pctW, barY - (pctH - barH) / 2, pctBuf, true, EpdFontFamily::BOLD);
  } else {
    renderer.drawLine(metaX, gaugeBottomY, metaX + metaW, gaugeBottomY, true);
    renderer.fillRect(metaX, gaugeBottomY - 2, 18, 2, true);
  }

  // --- Shelf (Books 1..3): cover, shadow, one-line title; selection = heavy frame + bold title ---
  for (int i = 1; i < bookCount; ++i) {
    const bool selected = (selectorIndex == i);
    const Rect well = shelfWell(i);
    drawCoverChrome(renderer, well, selected, kShadow);

    const int labelY = well.y + well.height + kShadow + 8;
    const EpdFontFamily::Style style = selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const int slotRight = cardX + (i - 1) * (slotW + colGap) + slotW;
    const std::string label =
        renderer.truncatedText(SMALL_FONT_ID, recentBooks[i].title.c_str(), slotRight - well.x, style);
    renderer.drawText(SMALL_FONT_ID, well.x, labelY, label.c_str(), true, style);
    if (selected) {
      renderer.fillRect(well.x, labelY + smallLineH + 1, std::min(well.width, 28), 3, true);
    }
  }
}

void MadeInALabTheme::drawButtonMenu(GfxRenderer& renderer, Rect rect, const int buttonCount, const int selectedIndex,
                                     const std::function<std::string(int index)>& buttonLabel,
                                     const std::function<UIIcon(int index)>& rowIcon) const {
  if (buttonCount <= 0) {
    return;
  }

  const int rowH = MadeInALabMetrics::values.menuRowHeight;
  const int maxVisible = std::max(1, std::min(6, (rect.height - 6) / rowH));
  const int totalPages = (buttonCount + maxVisible - 1) / maxVisible;
  const int safeSelected = (selectedIndex >= 0 && selectedIndex < buttonCount) ? selectedIndex : 0;
  const int currentPage = safeSelected / maxVisible;
  const int pageStart = currentPage * maxVisible;
  const int pageEnd = std::min(buttonCount, pageStart + maxVisible);

  const int scrollReserve =
      (totalPages > 1) ? (MadeInALabMetrics::values.scrollBarWidth + MadeInALabMetrics::values.scrollBarRightOffset + 4)
                       : 0;
  const int menuX = rect.x + kPad;
  const int menuW = rect.width - kPad * 2 - scrollReserve;

  // 2px structural rule separating Library Shelf from System Ledger Menu
  renderer.fillRect(menuX, rect.y, menuW, 2, true);
  const int listTop = rect.y + 4;

  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  for (int i = pageStart; i < pageEnd; ++i) {
    const int displayIdx = i - pageStart;
    const int y = listTop + displayIdx * rowH;
    const bool selected = (i == selectedIndex);
    const bool fg = !selected;

    if (selected) {
      renderer.fillRect(menuX, y + 1, menuW, rowH - 2, true);
      renderer.fillRect(menuX + 4, y + 8, kDetentWidth, rowH - 16, false);
    } else if (i + 1 < pageEnd && (i + 1) != selectedIndex) {
      renderer.drawLine(menuX, y + rowH - 1, menuX + menuW - 1, y + rowH - 1, true);
    }

    int textX = menuX + (selected ? 16 : 8);
    if (rowIcon != nullptr) {
      const UIIcon icon = rowIcon(i);
      if (icon != UIIcon::None) {
        drawGeometricIcon(renderer, icon, textX, y + (rowH - kIconSize) / 2, fg);
        textX += kIconSize + 12;
      }
    }

    const std::string label = buttonLabel(i);
    const int maxLabelW = std::max(0, menuX + menuW - textX - 24);
    const std::string truncLabel = renderer.truncatedText(UI_10_FONT_ID, label.c_str(), maxLabelW, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, textX, y + (rowH - lineH) / 2, truncLabel.c_str(), fg, EpdFontFamily::BOLD);

    drawChevronRight(renderer, menuX + menuW - 14, y + rowH / 2, fg);
  }

  // Bottom closing hairline under the ledger
  const int ledgerBottom = listTop + (pageEnd - pageStart) * rowH;
  if (selectedIndex != pageEnd - 1) {
    renderer.drawLine(menuX, ledgerBottom - 1, menuX + menuW - 1, ledgerBottom - 1, true);
  }

  drawCompactScrollBar(renderer, Rect{rect.x, listTop, rect.width, (pageEnd - pageStart) * rowH}, currentPage,
                       totalPages);
}

void MadeInALabTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                      const char* btn4, const bool allowInvertedText) const {
  if (!SETTINGS.showButtonHints) {
    return;
  }

  const GfxRenderer::Orientation origOrientation = renderer.getOrientation();
  const bool invertText = allowInvertedText && origOrientation == GfxRenderer::Orientation::PortraitInverted;
  renderer.setOrientation(invertText ? GfxRenderer::Orientation::PortraitInverted : GfxRenderer::Orientation::Portrait);

  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int barH = MadeInALabMetrics::values.buttonHintsHeight;
  const int barY = invertText ? 0 : (pageHeight - barH);

  // Clear full footer band and draw crisp full-width architectural rule
  renderer.fillRect(0, barY, pageWidth, barH, false);
  const int ruleY = invertText ? (barY + barH - 1) : barY;
  renderer.drawLine(0, ruleY, pageWidth - 1, ruleY, true);

  // Exact hardware button center X coordinates for X4 (480px) and X3 (528px)
  constexpr int x4Centers[] = {98, 186, 294, 382};
  constexpr int x3Centers[] = {104, 212, 316, 424};
  const int* centers = gpio.deviceIsX3() ? x3Centers : x4Centers;
  constexpr int slotWidth = 86;
  const char* labels[] = {btn1, btn2, btn3, btn4};

  const int lineH = renderer.getLineHeight(UI_10_FONT_ID);
  const int textY = barY + (barH - lineH) / 2 + (invertText ? -1 : 1);

  for (int i = 0; i < 4; ++i) {
    if (labels[i] == nullptr || labels[i][0] == '\0') {
      continue;
    }
    const int cx = centers[invertText ? (3 - i) : i];
    const int slotX = std::max(4, std::min(pageWidth - slotWidth - 4, cx - slotWidth / 2));

    // Crisp 2px registration tick mark directly over the physical button center
    const int tickY = invertText ? (ruleY - 2) : (ruleY + 1);
    renderer.fillRect(cx - 18, tickY, 36, 2, true);

    const std::string trunc = renderer.truncatedText(UI_10_FONT_ID, labels[i], slotWidth - 6, EpdFontFamily::BOLD);
    const int textW = renderer.getTextWidth(UI_10_FONT_ID, trunc.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, slotX + (slotWidth - textW) / 2, textY, trunc.c_str(), true, EpdFontFamily::BOLD);
  }

  renderer.setOrientation(origOrientation);
}

void MadeInALabTheme::drawSideButtonHints(const GfxRenderer& renderer, const char* topBtn,
                                          const char* bottomBtn) const {
  if (!SETTINGS.showButtonHints) {
    return;
  }

  const int screenWidth = renderer.getScreenWidth();
  const int btnW = MadeInALabMetrics::values.sideButtonHintsWidth;
  constexpr int btnH = 48;
  constexpr int gap = 6;

  auto drawSideCap = [&](const int x, const int y, const char* label, const bool rightBezel) {
    if (label == nullptr || label[0] == '\0') {
      return;
    }
    renderer.fillRect(x, y, btnW, btnH, false);
    renderer.drawRect(x, y, btnW, btnH, true);
    // 2px bezel-edge hardware registration bar
    renderer.fillRect(rightBezel ? (x + btnW - 2) : x, y, 2, btnH, true);
    const int textW = renderer.getTextWidth(SMALL_FONT_ID, label, EpdFontFamily::BOLD);
    const int textH = renderer.getTextHeight(SMALL_FONT_ID);
    const int textX = x + (btnW - textH) / 2;
    const int textY = y + (btnH + textW) / 2;
    renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, label, true, EpdFontFamily::BOLD);
  };

  if (gpio.deviceIsX3()) {
    constexpr int x3Y = 160;
    drawSideCap(2, x3Y, topBtn, false);
    drawSideCap(screenWidth - btnW - 2, x3Y, bottomBtn, true);
  } else {
    // X4 right-edge mechanical pair positioned below keyboard tips and clear of keys
    constexpr int x4TopY = 392;
    const int x = screenWidth - btnW - 2;
    drawSideCap(x, x4TopY, topBtn, true);
    drawSideCap(x, x4TopY + btnH + gap, bottomBtn, true);
  }
}

Rect MadeInALabTheme::drawPopup(const GfxRenderer& renderer, const char* message) const {
  const int screenW = renderer.getScreenWidth();
  const int screenH = renderer.getScreenHeight();
  const int y = static_cast<int>(screenH * MadeInALabMetrics::values.popupTopOffsetRatio);
  const int marginX = MadeInALabMetrics::values.popupMarginX;
  const int marginY = MadeInALabMetrics::values.popupMarginY;

  const int maxMsgW = std::max(80, screenW - kPad * 2 - marginX * 2);
  const std::string truncMsg = renderer.truncatedText(UI_10_FONT_ID, message, maxMsgW, EpdFontFamily::BOLD);
  const int textW = renderer.getTextWidth(UI_10_FONT_ID, truncMsg.c_str(), EpdFontFamily::BOLD);
  const int textH = renderer.getLineHeight(UI_10_FONT_ID);

  // Reserve explicit bottom track height so fillPopupProgress never touches text descenders
  constexpr int progressZoneH = 14;
  const int w = std::max(140, textW + marginX * 2);
  const int h = textH + marginY * 2 + progressZoneH;
  const int x = (screenW - w) / 2;

  drawElevatedFrame(renderer, x, y, w, h);

  // Top 3px solid black accent strip inside the toast frame
  renderer.fillRect(x + 2, y + 2, w - 4, 3, true);

  const int textX = x + (w - textW) / 2;
  const int textY = y + marginY + 1;
  renderer.drawText(UI_10_FONT_ID, textX, textY, truncMsg.c_str(), true, EpdFontFamily::BOLD);

  renderer.displayBuffer();
  return Rect{x, y, w, h};
}

void MadeInALabTheme::fillPopupProgress(const GfxRenderer& renderer, const Rect& layout, const int progress) const {
  const int clamped = std::max(0, std::min(100, progress));
  const int barMarginX = MadeInALabMetrics::values.popupMarginX;
  constexpr int barH = 6;
  const int barW = std::max(24, layout.width - barMarginX * 2);
  const int barX = layout.x + (layout.width - barW) / 2;
  const int barY = layout.y + layout.height - barH - 10;

  renderer.fillRect(barX, barY, barW, barH, false);
  renderer.drawRect(barX, barY, barW, barH, true);
  const int fillW = ((barW - 2) * clamped) / 100;
  if (fillW > 0) {
    renderer.fillRect(barX + 1, barY + 1, fillW, barH - 2, true);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void MadeInALabTheme::drawOptionPopup(const GfxRenderer& renderer, const char* title,
                                      const std::vector<std::string>& options, const int selectedIndex) const {
  if (options.empty()) {
    return;
  }

  const int pageW = renderer.getScreenWidth();
  const int pageH = renderer.getScreenHeight();
  const int innerPad = MadeInALabMetrics::values.optionPopupInnerPadding;
  const int sideMargin = MadeInALabMetrics::values.optionPopupDialogSideMargin;

  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int optH = renderer.getLineHeight(UI_10_FONT_ID);
  const int headerBandH = titleH + 18;
  const int rowH = optH + MadeInALabMetrics::values.optionPopupSelectionVPadding * 2;

  const int titleW = (title != nullptr) ? renderer.getTextWidth(UI_12_FONT_ID, title, EpdFontFamily::BOLD) : 0;
  const int maxTextW =
      std::accumulate(options.begin(), options.end(), titleW, [&renderer](const int best, const std::string& opt) {
        return std::max(best, renderer.getTextWidth(UI_10_FONT_ID, opt.c_str(), EpdFontFamily::BOLD));
      });

  const int maxDialogW = pageW - sideMargin * 2;
  const int dialogW = std::min(maxDialogW, std::max(220, maxTextW + innerPad * 2 + 44));
  const int listH = rowH * static_cast<int>(options.size());
  const int dialogH = headerBandH + innerPad + listH + innerPad;
  const int dialogX = (pageW - dialogW) / 2;
  const int dialogY = (pageH - dialogH) / 2;

  drawElevatedFrame(renderer, dialogX, dialogY, dialogW, dialogH);

  // Inverted solid black modal header bar
  renderer.fillRect(dialogX + 2, dialogY + 2, dialogW - 4, headerBandH - 2, true);
  if (title != nullptr && title[0] != '\0') {
    const std::string truncTitle =
        renderer.truncatedText(UI_12_FONT_ID, title, dialogW - innerPad * 2, EpdFontFamily::BOLD);
    const int tw = renderer.getTextWidth(UI_12_FONT_ID, truncTitle.c_str(), EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, dialogX + (dialogW - tw) / 2, dialogY + (headerBandH - titleH) / 2,
                      truncTitle.c_str(), false, EpdFontFamily::BOLD);
  }

  const int itemX = dialogX + innerPad;
  const int itemW = dialogW - innerPad * 2;
  const int listTop = dialogY + headerBandH + innerPad;
  const int count = static_cast<int>(options.size());

  for (int i = 0; i < count; ++i) {
    const int y = listTop + i * rowH;
    const bool selected = (i == selectedIndex);
    const bool fg = !selected;
    const EpdFontFamily::Style style = selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;

    if (selected) {
      renderer.fillRect(itemX, y + 1, itemW, rowH - 2, true);
      renderer.fillRect(itemX + 4, y + 7, kDetentWidth, rowH - 14, false);
    } else if (i + 1 < count && (i + 1) != selectedIndex) {
      renderer.drawLine(itemX, y + rowH - 1, itemX + itemW - 1, y + rowH - 1, true);
    }

    const std::string truncOpt = renderer.truncatedText(UI_10_FONT_ID, options[i].c_str(), itemW - 24, style);
    const int ow = renderer.getTextWidth(UI_10_FONT_ID, truncOpt.c_str(), style);
    renderer.drawText(UI_10_FONT_ID, itemX + (itemW - ow) / 2, y + (rowH - optH) / 2, truncOpt.c_str(), fg, style);
  }
}

void MadeInALabTheme::drawHelpText(const GfxRenderer& renderer, Rect rect, const char* label) const {
  if (label == nullptr || label[0] == '\0') {
    return;
  }
  const int safeW = rect.width - kPad * 2 - MadeInALabMetrics::values.sideButtonHintsWidth;
  const std::string trunc = renderer.truncatedText(SMALL_FONT_ID, label, std::max(40, safeW), EpdFontFamily::REGULAR);
  const int w = renderer.getTextWidth(SMALL_FONT_ID, trunc.c_str(), EpdFontFamily::REGULAR);
  renderer.drawText(SMALL_FONT_ID, rect.x + (rect.width - w) / 2, rect.y, trunc.c_str(), true, EpdFontFamily::REGULAR);
}

void MadeInALabTheme::drawTextField(const GfxRenderer& renderer, Rect rect, const int textWidth, const bool cursorMode,
                                    const int contentStartX, const int contentWidth) const {
  const int lineH = renderer.getLineHeight(UI_12_FONT_ID);
  const int padX = MadeInALabMetrics::values.textFieldHorizontalPadding;
  const int boxX =
      (contentWidth > 0) ? (rect.x + contentStartX - padX) : (rect.x + (rect.width - textWidth) / 2 - padX);
  const int boxW = (contentWidth > 0) ? (contentWidth + padX * 2) : (textWidth + padX * 2);
  const int boxY = rect.y - 8;
  const int boxH = rect.height + lineH + 16;

  // Full crisp 2px architectural input frame
  renderer.drawRect(boxX, boxY, boxW, boxH, 2, true);
  if (cursorMode) {
    // 4px solid left focus rail when cursor-editing inside the field
    renderer.fillRect(boxX, boxY, 4, boxH, true);
    renderer.fillRect(boxX, boxY + boxH - 3, boxW, 3, true);
  }
}

void MadeInALabTheme::drawKeyboardKey(const GfxRenderer& renderer, Rect rect, const char* label, const bool isSelected,
                                      const char* secondaryLabel, const KeyboardKeyType keyType,
                                      const bool inactiveSelection) const {
  const bool isSpecial = (keyType != KeyboardKeyType::Normal);
  const bool isDisabled = (keyType == KeyboardKeyType::Disabled);
  const bool invert = isSelected && !inactiveSelection;

  if (invert) {
    renderer.fillRect(rect.x, rect.y, rect.width, rect.height, true);
    // Subtle 2px white bottom-left detent corner inside focused key
    renderer.fillRect(rect.x + 2, rect.y + rect.height - 4, 6, 2, false);
  } else if (isSelected && inactiveSelection) {
    renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);
    renderer.drawRect(rect.x, rect.y, rect.width, rect.height, 2, true);
  } else {
    renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);
    if (!isDisabled) {
      renderer.drawRect(rect.x, rect.y, rect.width, rect.height, true);
      if (isSpecial) {
        // Weighted 2px bottom edge on function keys (shift, #@!, Space, Del, OK)
        renderer.fillRect(rect.x, rect.y + rect.height - 2, rect.width, 2, true);
      }
    }
  }

  const bool fg = !invert;

  if (keyType == KeyboardKeyType::Space) {
    const int barW = std::max(16, rect.width * 45 / 100);
    const int barX = rect.x + (rect.width - barW) / 2;
    const int barY = rect.y + rect.height / 2 + 3;
    renderer.fillRect(barX, barY, barW, 2, fg);
    renderer.fillRect(barX, barY - 4, 2, 4, fg);
    renderer.fillRect(barX + barW - 2, barY - 4, 2, 4, fg);
    return;
  }

  if (keyType == KeyboardKeyType::Del) {
    const int cx = rect.x + rect.width / 2;
    const int cy = rect.y + rect.height / 2;
    const int arrowLen = std::max(14, rect.width * 34 / 100);
    const int head = std::max(4, rect.height / 6);
    const int x0 = cx - arrowLen / 2;
    const int x1 = cx + arrowLen / 2;
    renderer.drawLine(x0, cy, x1, cy, 2, fg);
    renderer.drawLine(x0, cy, x0 + head, cy - head, 2, fg);
    renderer.drawLine(x0, cy, x0 + head, cy + head, 2, fg);
    return;
  }

  const bool hasSecondary = (secondaryLabel != nullptr && secondaryLabel[0] != '\0');
  const int primaryFont = (isSpecial || hasSecondary) ? UI_10_FONT_ID : UI_12_FONT_ID;
  const EpdFontFamily::Style primaryStyle = (isSpecial || invert) ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int itemW = renderer.getTextWidth(primaryFont, label, primaryStyle);
  const int lineH = renderer.getLineHeight(primaryFont);

  if (hasSecondary) {
    // Separate primary glyph (bottom-left) from secondary legend (top-right) with clean air
    const int secW = renderer.getTextWidth(SMALL_FONT_ID, secondaryLabel);
    const int secX = rect.x + rect.width - secW - MadeInALabMetrics::values.keyboardSecondaryLabelRightPadding;
    const int secY = rect.y + MadeInALabMetrics::values.keyboardSecondaryLabelTopPadding;
    renderer.drawText(SMALL_FONT_ID, secX, secY, secondaryLabel, fg);

    const int textX = rect.x + 6;
    const int textY = rect.y + std::max(2, rect.height - lineH - 4);
    renderer.drawText(primaryFont, textX, textY, label, fg, primaryStyle);
  } else {
    const int textX = rect.x + (rect.width - itemW) / 2;
    const int textY = rect.y + (rect.height - lineH) / 2;
    renderer.drawText(primaryFont, textX, textY, label, fg, primaryStyle);
  }
}
