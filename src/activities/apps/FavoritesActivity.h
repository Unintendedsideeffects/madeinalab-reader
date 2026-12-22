#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#include "util/FavoritesStore.h"

class FavoritesActivity final : public Activity {
  static constexpr unsigned long FEEDBACK_POPUP_MS = 1500;
  enum class FeedbackPopup : uint8_t { None, MissingFile, DeleteFailed };

  ButtonNavigator buttonNavigator;
  std::vector<FavoriteBook> books;
  int selectedIndex = 0;
  FeedbackPopup feedbackPopup = FeedbackPopup::None;
  unsigned long feedbackShowTime = 0UL;

 public:
  explicit FavoritesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Favorites", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
};
