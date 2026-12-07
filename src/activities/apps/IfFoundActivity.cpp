#include "IfFoundActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "features/status_overlay/Layout.h"
#include "fontIds.h"
#include "util/IfFoundFile.h"

namespace {
constexpr int kMaxWrappedLines = 200;
constexpr int kBodyMarginX = 24;
}  // namespace

void IfFoundActivity::loadContent() {
  bodyLines.clear();
  scrollOffset = 0;

  const std::string path = IfFoundFile::findPath();
  const std::string text = path.empty() ? std::string{} : IfFoundFile::readNormalized(path);
  if (text.empty()) {
    bodyLines.emplace_back("No /if_found.txt found on SD card.");
    bodyLines.emplace_back("");
    bodyLines.emplace_back("Add /if_found.txt with your contact info");
    bodyLines.emplace_back("or edit it via POST /api/if-found.");
    return;
  }

  const int maxWidth = renderer.getScreenWidth() - kBodyMarginX * 2;
  size_t start = 0;
  while (start <= text.size() && static_cast<int>(bodyLines.size()) < kMaxWrappedLines) {
    const size_t nl = text.find('\n', start);
    const std::string para = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
    if (para.empty()) {
      bodyLines.emplace_back();
    } else {
      const int remaining = kMaxWrappedLines - static_cast<int>(bodyLines.size());
      const auto wrapped = renderer.wrappedText(UI_10_FONT_ID, para.c_str(), maxWidth, remaining);
      bodyLines.insert(bodyLines.end(), wrapped.begin(), wrapped.end());
    }
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
}

int IfFoundActivity::getVisibleBodyLineCount() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = features::status_overlay::topInset() + metrics.topPadding + metrics.headerHeight + 16;
  const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - 16;
  const int lineH = std::max(16, renderer.getLineHeight(UI_10_FONT_ID) + 4);
  return std::max(1, (bottom - top) / lineH);
}

int IfFoundActivity::getMaxScrollOffset() const {
  const int visible = getVisibleBodyLineCount();
  const int total = static_cast<int>(bodyLines.size());
  return std::max(0, total - visible);
}

void IfFoundActivity::onEnter() {
  Activity::onEnter();
  loadContent();
  requestUpdate();
}

void IfFoundActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  const int maxScroll = getMaxScrollOffset();
  if (maxScroll <= 0) return;

  buttonNavigator.onNext([this, maxScroll] {
    if (scrollOffset < maxScroll) {
      ++scrollOffset;
      requestUpdate();
    }
  });
  buttonNavigator.onPrevious([this] {
    if (scrollOffset > 0) {
      --scrollOffset;
      requestUpdate();
    }
  });
}

void IfFoundActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = features::status_overlay::topInset();
  const int pageWidth = renderer.getScreenWidth();

  GUI.drawHeader(renderer, Rect{0, top + metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_IF_FOUND));

  const int contentTop = top + metrics.topPadding + metrics.headerHeight + 16;
  const int lineH = std::max(16, renderer.getLineHeight(UI_10_FONT_ID) + 4);
  const int visible = getVisibleBodyLineCount();
  const int endIdx = std::min(static_cast<int>(bodyLines.size()), scrollOffset + visible);

  int y = contentTop;
  for (int i = scrollOffset; i < endIdx; ++i) {
    if (!bodyLines[static_cast<size_t>(i)].empty()) {
      renderer.drawText(UI_10_FONT_ID, kBodyMarginX, y, bodyLines[static_cast<size_t>(i)].c_str());
    }
    y += lineH;
  }

  const bool scrollable = getMaxScrollOffset() > 0;
  const auto labels =
      mappedInput.mapLabels(tr(STR_BACK), "", scrollable ? tr(STR_DIR_UP) : "", scrollable ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
