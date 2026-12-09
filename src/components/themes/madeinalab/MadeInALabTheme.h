#pragma once

#include "components/themes/BaseTheme.h"

class GfxRenderer;

namespace MadeInALabMetrics {
constexpr ThemeMetrics values = {
    .batteryWidth = 22,
    .batteryHeight = 12,
    .topPadding = 2,
    .batteryBarHeight = 0,
    .headerHeight = 46,
    .verticalSpacing = 10,
    .previewPadding = 12,
    .previewHeightPercent = 30,
    .contentSidePadding = 20,
    .listRowHeight = 38,
    .listWithSubtitleRowHeight = 58,
    .menuRowHeight = 46,
    .menuSpacing = 0,
    .tabSpacing = 0,
    .tabBarHeight = 38,
    .scrollBarWidth = 4,
    .scrollBarRightOffset = 6,
    .homeTopPadding = 0,
    // Baked thumbnail height: at least the tallest cover well, because drawBitmap only scales down.
    .homeCoverHeight = 472,
    .homeCoverTileHeight = 456,
    .homeRecentBooksCount = 4,
    .homeContinueReadingInMenu = false,
    .homeMenuTopOffset = 0,
    .homeContentTopOffset = 0,
    .homeNavigationMode = HomeNavigationMode::CoverCarouselAxisSplit,
    .homeCoverGridColumns = 4,
    .homeCoverGridRows = 1,
    .homeMenuColumns = 1,
    .homeUsesCarouselCache = false,
    .homeUsesDualSizeCoverThumbs = false,
    .homeCoverThumbCenterW = 0,
    .homeCoverThumbCenterH = 0,
    .homeCoverThumbSideW = 0,
    .homeCoverThumbSideH = 0,
    .homeStartInMenuWhenEmpty = true,
    .buttonHintsHeight = 38,
    .sideButtonHintsWidth = 22,
    .progressBarHeight = 14,
    .progressBarMarginTop = 2,
    .statusBarHorizontalMargin = 17,
    .statusBarVerticalMargin = 28,
    .keyboardKeyWidth = 38,
    .keyboardKeyHeight = 48,
    .keyboardKeySpacing = 4,
    .keyboardBottomKeyHeight = 38,
    .keyboardBottomKeySpacing = 6,
    .keyboardBottomAligned = true,
    .keyboardCenteredText = true,
    .keyboardVerticalOffset = -4,
    .keyboardTextFieldWidthPercent = 88,
    .keyboardWidthPercent = 88,
    .keyboardKeyCornerRadius = 0,
    .keyboardFillUnselected = false,
    .keyboardOutlineAllUnselected = true,
    .keyboardDrawSpecialOutlineWhenUnselected = true,
    .keyboardSecondaryLabelRightPadding = 3,
    .keyboardSecondaryLabelTopPadding = 2,
    .keyboardMinArrowHeadSize = 4,
    .popupTopOffsetRatio = 0.16f,
    .popupMarginX = 20,
    .popupMarginY = 14,
    .popupFrameThickness = 2,
    .popupCornerRadius = 0,
    .popupTextBold = true,
    .popupTextInverted = false,
    .popupTextBaselineOffsetY = 0,
    .popupProgressBarHeight = 4,
    .popupProgressDrawOutline = true,
    .popupProgressClampPercent = true,
    .popupProgressFillInverted = false,
    .popupProgressOutlineInverted = false,
    .optionPopupItemSpacing = 0,
    .optionPopupInnerPadding = 16,
    .optionPopupSelectionHPadding = 14,
    .optionPopupSelectionVPadding = 10,
    .optionPopupTitleGap = 10,
    .optionPopupUseSmallFont = true,
    .optionPopupOptionFontBold = false,
    .optionPopupSelectionRadius = 0,
    .optionPopupSelectionLight = false,
    .optionPopupDrawAllRows = false,
    .optionPopupDialogSideMargin = 28,
    .optionPopupTitleSeparator = true,
    .textFieldHorizontalPadding = 10,
    .textFieldNormalThickness = 2,
    .textFieldCursorThickness = 3,
    .textFieldLineEndOffset = 0,
};
}  // namespace MadeInALabMetrics

// Flagship MADEINALAB theme ("Atelier Grid").
// Pure 1-bit Swiss editorial grid with sharp 90-degree geometry, solid-ink
// inversion focus states, offset solid-ink shadows on overlays, an asymmetric
// Hero + 3-slot Specimen Shelf on Home, and orientation-safe geometric icons.
class MadeInALabTheme : public BaseTheme {
 public:
  void drawProgressBar(const GfxRenderer& renderer, Rect rect, size_t current, size_t total) const override;
  void drawBatteryLeft(const GfxRenderer& renderer, Rect rect, bool showPercentage = true) const override;
  void drawBatteryRight(const GfxRenderer& renderer, Rect rect, bool showPercentage = true,
                        int textY = -1) const override;
  void fillBatteryIcon(const GfxRenderer& renderer, Rect rect, uint16_t percentage) const override;
  void drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3, const char* btn4,
                       bool allowInvertedText = false) const override;
  void drawSideButtonHints(const GfxRenderer& renderer, const char* topBtn, const char* bottomBtn) const override;
  int getListPageItems(int contentHeight, bool hasSubtitle) const override;
  void drawList(const GfxRenderer& renderer, Rect rect, int itemCount, int selectedIndex,
                const std::function<std::string(int index)>& rowTitle,
                const std::function<std::string(int index)>& rowSubtitle = nullptr,
                const std::function<UIIcon(int index)>& rowIcon = nullptr,
                const std::function<std::string(int index)>& rowValue = nullptr, bool highlightValue = false,
                const std::function<bool(int index)>& rowDimmed = nullptr,
                const std::function<bool(int index)>& isHeader = nullptr) const override;
  void drawHeader(const GfxRenderer& renderer, Rect rect, const char* title,
                  const char* subtitle = nullptr) const override;
  void drawSubHeader(const GfxRenderer& renderer, Rect rect, const char* label,
                     const char* rightLabel = nullptr) const override;
  void drawTabBar(const GfxRenderer& renderer, Rect rect, const std::vector<TabInfo>& tabs,
                  bool selected) const override;
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           const std::function<bool()>& storeCoverBuffer, float progressPercent = -1.0f) const override;
  void drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                      const std::function<std::string(int index)>& buttonLabel,
                      const std::function<UIIcon(int index)>& rowIcon) const override;
  Rect drawPopup(const GfxRenderer& renderer, const char* message) const override;
  void drawOptionPopup(const GfxRenderer& renderer, const char* title, const std::vector<std::string>& options,
                       int selectedIndex) const override;
  void fillPopupProgress(const GfxRenderer& renderer, const Rect& layout, int progress) const override;
  void drawHelpText(const GfxRenderer& renderer, Rect rect, const char* label) const override;
  void drawTextField(const GfxRenderer& renderer, Rect rect, int textWidth, bool cursorMode = false,
                     int contentStartX = 0, int contentWidth = 0) const override;
  void drawKeyboardKey(const GfxRenderer& renderer, Rect rect, const char* label, bool isSelected,
                       const char* secondaryLabel = nullptr, KeyboardKeyType keyType = KeyboardKeyType::Normal,
                       bool inactiveSelection = false) const override;
  bool showsFileIcons() const override { return true; }
};
