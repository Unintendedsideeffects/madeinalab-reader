#include "BooksTabActivity.h"

#if ENABLE_BOOKS_TAB_UI

#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "OpdsServerStore.h"
#include "activities/browser/OpdsBookBrowserActivity.h"
#include "activities/home/MyLibraryActivity.h"
#include "activities/home/RecentBooksGridActivity.h"
#include "activities/settings/OpdsServerListActivity.h"
#include "components/TabStrip.h"
#include "components/themes/BaseTheme.h"

std::unique_ptr<Activity> makeBooksTabActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<BooksTabActivity>(renderer, mappedInput);
}

void BooksTabActivity::onEnter() {
  Activity::onEnter();
  OPDS_STORE.loadFromFile();
  // Recents | Books | <catalog> | Settings: the catalog tab is named after the first OPDS server.
  const auto& servers = OPDS_STORE.getServers();
  catalogLabel =
      servers.empty() || servers.front().name.empty() ? std::string(tr(STR_BOOKS_TAB_OPDS)) : servers.front().name;
  tabs = books_tab_model::make(tr(STR_RECENTS), tr(STR_BOOKS), catalogLabel.c_str(), tr(STR_BOOKS_TAB_SETTINGS));
  selectedTab = kRecentTab;
  stripFocused = false;
  switchToTab(kRecentTab);
  requestUpdate();
}

void BooksTabActivity::onExit() {
  // ActivityManager already holds RenderLock when calling onExit() (exitActivity()
  // and stack teardown in processPendingActivities()). The rendering mutex is not
  // recursive, so do not take RenderLock again here.
  Activity::setEmbeddedActivityLauncher(nullptr, nullptr, nullptr);
  destroyChildLocked();
  tabs.clear();
  Activity::onExit();
}

void BooksTabActivity::bindEmbeddedLauncher() {
  auto* activity = activeChild->asActivity();
  Activity::setEmbeddedActivityLauncher(activity, this, &BooksTabActivity::launchEmbedded);
}

void BooksTabActivity::launchEmbedded(void* context, std::unique_ptr<Activity>&& activity,
                                      ActivityResultHandler resultHandler) {
  auto* host = static_cast<BooksTabActivity*>(context);
  host->startActivityForResult(std::move(activity),
                               [host, handler = std::move(resultHandler)](const ActivityResult& result) {
                                 if (host->activeChild) {
                                   handler(result);
                                 }
                               });
}

void BooksTabActivity::paintStrip(void* context) {
  auto* host = static_cast<BooksTabActivity*>(context);
  drawTabStrip(host->renderer, Rect{0, 0, host->renderer.getScreenWidth(), TabView::kTabStripHeight}, host->tabs,
               host->selectedTab);
}

void BooksTabActivity::destroyChildLocked() {
  catalogChild = nullptr;
  if (activeChild) {
    activeChild->setHostStripPainter(nullptr, nullptr);
    activeChild->exit();
    activeChild.reset();
  }
}

BooksTabActivity::BuiltChild BooksTabActivity::buildChild(const size_t targetTab) {
  BuiltChild built;
  if (targetTab == kRecentTab) {
    built.view = makeUniqueNoThrow<RecentBooksGridActivity>(renderer, mappedInput, /*hostedInStrip=*/true);
  } else if (targetTab == kFilesTab) {
    built.view = makeUniqueNoThrow<MyLibraryActivity>(renderer, mappedInput, "/", /*embedded=*/true);
  } else if (targetTab == kOpdsTab) {
    const auto& servers = OPDS_STORE.getServers();
    const OpdsServer server = servers.empty() ? OpdsServer{} : servers.front();
    auto catalog = makeUniqueNoThrow<OpdsBookBrowserActivity>(renderer, mappedInput, server, /*hosted=*/true);
    built.catalog = catalog.get();
    built.view = std::move(catalog);
  } else if (targetTab == kSettingsTab) {
    built.view =
        makeUniqueNoThrow<OpdsServerListActivity>(renderer, mappedInput, /*pickerMode=*/false, /*embedded=*/true);
  }
  return built;
}

bool BooksTabActivity::switchToTab(const size_t targetTab) {
  BuiltChild next = buildChild(targetTab);
  if (!next.view) {
    LOG_ERR("BTAB", "Failed to allocate child for tab %zu", targetTab);
    return false;
  }

  next.view->setHostStripPainter(this, &BooksTabActivity::paintStrip);

  // Follow ActivityManager's swap order: destroy the outgoing child and install
  // the new one under RenderLock, then release the lock before calling enter()
  // (children may acquire their own RenderLock during enter()).
  {
    RenderLock lock;
    Activity::setEmbeddedActivityLauncher(nullptr, nullptr, nullptr);
    destroyChildLocked();
    selectedTab = targetTab;
    catalogChild = next.catalog;
    activeChild = std::move(next.view);
  }

  bindEmbeddedLauncher();
  activeChild->enter();
  return true;
}

void BooksTabActivity::selectAdjacentTab(const int direction) {
  const size_t next = books_tab_model::move(tabs, selectedTab, direction);
  if (next == selectedTab) {
    return;
  }
  if (switchToTab(next)) {
    requestUpdate();
  }
}

void BooksTabActivity::loop() {
  if (stripFocused) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      onGoHome();
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
      selectAdjacentTab(-1);
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
      selectAdjacentTab(1);
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
               mappedInput.wasReleased(MappedInputManager::Button::Down)) {
      stripFocused = false;
      requestUpdate();
    }
    return;
  }

  // Left/Right ALWAYS switch tabs; children never see them.
  if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
    selectAdjacentTab(-1);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Right)) {
    selectAdjacentTab(1);
    return;
  }

  // Up at the top of a list: the catalog opens search (its old Left gesture); elsewhere it
  // focuses the strip, which Confirm/Down leave again.
  if (activeChild && activeChild->atNavigationTop() && mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    if (!(catalogChild != nullptr && catalogChild->openSearch())) {
      stripFocused = true;
      requestUpdate();
    }
    return;
  }

  if (activeChild) {
    activeChild->loop();
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome();
  }
}

void BooksTabActivity::render(RenderLock&& lock) {
  if (activeChild) {
    activeChild->render(std::move(lock));
    return;
  }

  renderer.clearScreen();
  drawTabStrip(renderer, Rect{0, 0, renderer.getScreenWidth(), TabView::kTabStripHeight}, tabs, selectedTab);
  renderer.displayBuffer();
}

bool BooksTabActivity::blocksBackgroundServer() { return selectedTab == kOpdsTab; }

bool BooksTabActivity::preventAutoSleep() { return selectedTab == kOpdsTab; }

#endif  // ENABLE_BOOKS_TAB_UI
