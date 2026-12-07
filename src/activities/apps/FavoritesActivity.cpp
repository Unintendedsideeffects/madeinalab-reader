#include "FavoritesActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "features/status_overlay/Layout.h"
#include "fontIds.h"
#include "util/FavoritesStore.h"

void FavoritesActivity::onEnter() {
  Activity::onEnter();
  FAVORITES.ensureLoaded();
  selectedIndex = 0;
  requestUpdate();
}

void FavoritesActivity::onExit() {
  Activity::onExit();
  FAVORITES.unload();
}

void FavoritesActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  const auto& books = FAVORITES.getBooks();
  if (books.empty()) {
    return;
  }

  const int count = static_cast<int>(books.size());
  if (selectedIndex >= count) selectedIndex = count - 1;

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    const std::string path = books[static_cast<size_t>(selectedIndex)].path;
    if (Storage.exists(path.c_str())) {
      activityManager.goToReader(path);
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    FAVORITES.removeBook(books[static_cast<size_t>(selectedIndex)].path);
    const int nextCount = static_cast<int>(FAVORITES.getCount());
    if (selectedIndex >= nextCount && nextCount > 0) {
      selectedIndex = nextCount - 1;
    } else if (nextCount == 0) {
      selectedIndex = 0;
    }
    requestUpdate();
    return;
  }

  buttonNavigator.onNext([this, count] {
    selectedIndex = (selectedIndex + 1) % count;
    requestUpdate();
  });
  buttonNavigator.onPrevious([this, count] {
    selectedIndex = (selectedIndex + count - 1) % count;
    requestUpdate();
  });
}

void FavoritesActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = features::status_overlay::topInset();
  const int pageWidth = renderer.getScreenWidth();

  GUI.drawHeader(renderer, Rect{0, top + metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_FAVORITES));

  const int contentTop = top + metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int contentHeight = renderer.getScreenHeight() - contentTop - metrics.buttonHintsHeight;

  const auto& books = FAVORITES.getBooks();
  if (books.empty()) {
    renderer.drawCenteredText(UI_10_FONT_ID, contentTop + contentHeight / 2 - 12, "No favorite books saved");
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  GUI.drawList(
      renderer, Rect{0, contentTop, pageWidth, contentHeight}, static_cast<int>(books.size()), selectedIndex,
      [&books](int index) { return books[static_cast<size_t>(index)].title; },
      [&books](int index) { return books[static_cast<size_t>(index)].author; });

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DELETE), "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
