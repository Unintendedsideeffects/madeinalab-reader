#pragma once

#include <FeatureFlags.h>

#include <memory>

#include "activities/Activity.h"

#if ENABLE_BOOKS_TAB_UI

#include <string>
#include <vector>

#include "activities/books/BooksTabModel.h"
#include "activities/books/TabView.h"

class BooksTabActivity final : public Activity {
 public:
  explicit BooksTabActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("BooksTab", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool blocksBackgroundServer() override;
  bool preventAutoSleep() override;

 private:
  static constexpr size_t kRecentTab = 0;
  static constexpr size_t kFilesTab = 1;
  static constexpr size_t kOpdsTab = 2;
  static constexpr size_t kSettingsTab = 3;

  struct BuiltChild {
    std::unique_ptr<TabView> view;
    class OpdsBookBrowserActivity* catalog = nullptr;
  };

  std::vector<books_tab_model::BooksTab> tabs;
  std::string catalogLabel;  // backs the catalog tab's label (first OPDS server's name)
  std::unique_ptr<TabView> activeChild;
  class OpdsBookBrowserActivity* catalogChild = nullptr;  // activeChild when the catalog tab is open
  size_t selectedTab = kRecentTab;
  bool stripFocused = false;

  static void launchEmbedded(void* context, std::unique_ptr<Activity>&& activity, ActivityResultHandler resultHandler);
  static void paintStrip(void* context);
  void bindEmbeddedLauncher();
  BuiltChild buildChild(size_t targetTab);
  bool switchToTab(size_t targetTab);
  void destroyChildLocked();
  void selectAdjacentTab(int direction);
};

std::unique_ptr<Activity> makeBooksTabActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

#else

inline std::unique_ptr<Activity> makeBooksTabActivity(GfxRenderer&, MappedInputManager&) { return nullptr; }

#endif  // ENABLE_BOOKS_TAB_UI
