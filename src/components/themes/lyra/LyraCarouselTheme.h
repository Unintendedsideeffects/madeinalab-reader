#pragma once

#include "components/themes/lyra/LyraTheme.h"

class GfxRenderer;

// Lyra Carousel theme metrics (zero runtime cost)
namespace LyraCarouselMetrics {
constexpr ThemeMetrics values = {.batteryWidth = 16,
                                 .batteryHeight = 12,
                                 .topPadding = 5,
                                 .batteryBarHeight = 40,
                                 .headerHeight = 84,
                                 .verticalSpacing = 16,
                                 .contentSidePadding = 20,
                                 .listRowHeight = 35,
                                 .listWithSubtitleRowHeight = 60,
                                 .menuRowHeight = 64,
                                 .menuSpacing = 8,
                                 .tabSpacing = 8,
                                 .tabBarHeight = 40,
                                 .scrollBarWidth = 4,
                                 .scrollBarRightOffset = 5,
                                 .homeTopPadding = 28,
                                 .homeCoverHeight = 600,
                                 .homeCoverTileHeight = 660,
                                 .homeRecentBooksCount = 3,
                                 .homeContinueReadingInMenu = false,
                                 .homeMenuTopOffset = 16,
                                 .homeContentTopOffset = 0,
                                 .homeNavigationMode = HomeNavigationMode::CarouselUnified,
                                 .homeCoverGridColumns = 1,
                                 .homeCoverGridRows = 1,
                                 .homeMenuColumns = 1,
                                 .homeUsesCarouselCache = false,
                                 .homeUsesDualSizeCoverThumbs = true,
                                 .homeCoverThumbCenterW = 296,
                                 .homeCoverThumbCenterH = 468,
                                 .homeCoverThumbSideW = 0,
                                 .homeCoverThumbSideH = LyraMetrics::values.homeCoverHeight,
                                 .homeStartInMenuWhenEmpty = false,
                                 .buttonHintsHeight = 40,
                                 .sideButtonHintsWidth = 30,
                                 .progressBarHeight = 16,
                                 .progressBarMarginTop = 1,
                                 .statusBarHorizontalMargin = 5,
                                 .statusBarVerticalMargin = 24,
                                 .keyboardKeyWidth = 31,
                                 .keyboardKeyHeight = 50,
                                 .keyboardKeySpacing = 0,
                                 .keyboardBottomKeyHeight = 35,
                                 .keyboardBottomKeySpacing = 5,
                                 .keyboardBottomAligned = true,
                                 .keyboardCenteredText = true,
                                 .keyboardVerticalOffset = -7,
                                 .keyboardTextFieldWidthPercent = 85,
                                 .keyboardWidthPercent = 90,
                                 .keyboardKeyCornerRadius = 6};
}

class LyraCarouselTheme : public LyraTheme {
 public:
  // Exact 1:1 pixel dimensions for the displayed center cover (316-20 x 488-20).
  // Side cards reuse the shared 226px Lyra thumbnail (thumb_226.bmp) to avoid a duplicate thumb file.
  static constexpr int kCenterCoverW = 296;
  static constexpr int kCenterCoverH = 468;
  static constexpr int kSideCoverW = 0;
  static constexpr int kSideCoverH = LyraMetrics::values.homeCoverHeight;

  static void setPreRenderIndex(int idx);
  void prepareCarouselFrame(int centerIdx) const override;
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           const std::function<bool()>& storeCoverBuffer, float progressPercent = -1.0f) const override;
  void drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                      const std::function<std::string(int index)>& buttonLabel,
                      const std::function<UIIcon(int index)>& rowIcon) const override;
  // Partial-update overlay for icon row without re-rendering the cover strip.
  void drawCarouselMenuSelectionOverlay(const GfxRenderer& renderer, int buttonCount, int selectedIndex,
                                        const std::function<std::string(int index)>& buttonLabel,
                                        const std::function<UIIcon(int index)>& rowIcon) const override;
  void drawCarouselBorder(GfxRenderer& renderer, Rect coverRect, const std::vector<RecentBook>& recentBooks,
                          int centerIdx, bool inCarouselRow) const override;
  void drawCarouselProgressOverlay(GfxRenderer& renderer, Rect coverRect, const std::vector<RecentBook>& recentBooks,
                                   int centerIdx, float progressPercent) const override;
  void drawList(const GfxRenderer& renderer, Rect rect, int itemCount, int selectedIndex,
                const std::function<std::string(int index)>& rowTitle,
                const std::function<std::string(int index)>& rowSubtitle = {},
                const std::function<UIIcon(int index)>& rowIcon = {},
                const std::function<std::string(int index)>& rowValue = {}, bool highlightValue = false,
                const std::function<bool(int index)>& rowDimmed = {},
                const std::function<bool(int index)>& isHeader = {}) const override;
};
