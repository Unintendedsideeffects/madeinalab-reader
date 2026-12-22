#include "FavoritesActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>

#include <cstddef>
#include <utility>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "features/status_overlay/Layout.h"
#include "fontIds.h"

void FavoritesActivity::onEnter() {
  Activity::onEnter();
  std::vector<FavoriteBook> loadedBooks;
  FAVORITES.loadSnapshot(loadedBooks);
  {
    RenderLock lock(*this);
    books = std::move(loadedBooks);
    selectedIndex = 0;
    feedbackPopup = FeedbackPopup::None;
  }
  requestUpdate();
}

void FavoritesActivity::onExit() {
  Activity::onExit();
  // Caller already holds the RenderLock.
  books.clear();
  books.shrink_to_fit();
  feedbackPopup = FeedbackPopup::None;
}

void FavoritesActivity::loop() {
  if (feedbackPopup != FeedbackPopup::None && (millis() - feedbackShowTime) >= FEEDBACK_POPUP_MS) {
    {
      RenderLock lock(*this);
      feedbackPopup = FeedbackPopup::None;
    }
    requestUpdate();
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  if (books.empty()) {
    return;
  }

  const int count = static_cast<int>(books.size());
  if (selectedIndex >= count) {
    RenderLock lock(*this);
    selectedIndex = count - 1;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    const std::string path = books[static_cast<size_t>(selectedIndex)].path;
    if (Storage.exists(path.c_str())) {
      activityManager.goToReader(path);
    } else {
      {
        RenderLock lock(*this);
        feedbackPopup = FeedbackPopup::MissingFile;
        feedbackShowTime = millis();
      }
      requestUpdate();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    const size_t deleteIndex = static_cast<size_t>(selectedIndex);
    const std::string path = books[deleteIndex].path;
    if (FAVORITES.removeBook(path)) {
      RenderLock lock(*this);
      if (deleteIndex < books.size() && books[deleteIndex].path == path) {
        books.erase(books.begin() + static_cast<std::ptrdiff_t>(deleteIndex));
      }
      const int nextCount = static_cast<int>(books.size());
      if (selectedIndex >= nextCount && nextCount > 0) {
        selectedIndex = nextCount - 1;
      } else if (nextCount == 0) {
        selectedIndex = 0;
      }
      feedbackPopup = FeedbackPopup::None;
    } else {
      RenderLock lock(*this);
      feedbackPopup = FeedbackPopup::DeleteFailed;
      feedbackShowTime = millis();
    }
    requestUpdate();
    return;
  }

  buttonNavigator.onNext([this, count] {
    {
      RenderLock lock(*this);
      selectedIndex = (selectedIndex + 1) % count;
      feedbackPopup = FeedbackPopup::None;
    }
    requestUpdate();
  });
  buttonNavigator.onPrevious([this, count] {
    {
      RenderLock lock(*this);
      selectedIndex = (selectedIndex + count - 1) % count;
      feedbackPopup = FeedbackPopup::None;
    }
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

  if (books.empty()) {
    renderer.drawCenteredText(UI_10_FONT_ID, contentTop + contentHeight / 2 - 12, tr(STR_NO_FAVORITES));
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  GUI.drawList(
      renderer, Rect{0, contentTop, pageWidth, contentHeight}, static_cast<int>(books.size()), selectedIndex,
      [this](int index) { return books[static_cast<size_t>(index)].title; },
      [this](int index) { return books[static_cast<size_t>(index)].author; });

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DELETE), "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  if (feedbackPopup == FeedbackPopup::MissingFile) {
    GUI.drawPopup(renderer, tr(STR_FILE_OPEN_FAILED));
  } else if (feedbackPopup == FeedbackPopup::DeleteFailed) {
    GUI.drawPopup(renderer, tr(STR_FAILED_LOWER));
  }

  renderer.displayBuffer();
}
