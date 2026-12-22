#pragma once
#include <FeatureFlags.h>

#if ENABLE_POKEMON_PARTY
#include "util/PokemonPartySprites.h"
#endif

#include <algorithm>
#include <array>
#include <vector>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#include "util/LibraryShelfStore.h"
#include "util/RecentBooksStore.h"

namespace home_recents {

// Merge local recent books with OPDS shelf entries, stopping once `maxBooks` is
// reached so `recentBooks` never exceeds the theme's `homeRecentBooksCount`.
// Navigation, Confirm, and drawing all rely on this invariant.
inline std::vector<RecentBook> mergeRecentBooksWithShelf(const std::vector<RecentBook>& storedBooks,
                                                         const std::vector<LibraryShelfEntry>& shelfEntries,
                                                         const int maxBooks) {
  std::vector<RecentBook> merged;
  if (maxBooks <= 0) {
    return merged;
  }
  const size_t cap = static_cast<size_t>(maxBooks);
  const size_t storedCount = std::min(cap, storedBooks.size());
  const size_t shelfCount = std::min(cap - storedCount, shelfEntries.size());
  merged.reserve(storedCount + shelfCount);
  for (size_t i = 0; i < storedCount; ++i) {
    merged.push_back(storedBooks[i]);
  }
  for (size_t i = 0; i < shelfCount; ++i) {
    const auto& shelfEntry = shelfEntries[i];
    merged.push_back({"opds://" + shelfEntry.href, shelfEntry.title, shelfEntry.author, ""});
  }
  return merged;
}

// Reselect `targetPath` after reloading recent books if it is still listed;
// otherwise clamp `fallbackIndex` into the reloaded list.
inline int selectBookIndexAfterReload(const std::vector<RecentBook>& recentBooks, const std::string& targetPath,
                                      const int fallbackIndex) {
  if (recentBooks.empty()) {
    return 0;
  }
  for (size_t i = 0; i < recentBooks.size(); ++i) {
    if (recentBooks[i].path == targetPath) {
      return static_cast<int>(i);
    }
  }
  return std::clamp(fallbackIndex, 0, static_cast<int>(recentBooks.size()) - 1);
}

}  // namespace home_recents

struct Rect;
enum class UIIcon : uint8_t;

// Identity for each Home menu entry. The ordered `menuModel` below is the ONE
// source of truth for what the menu contains and in what order. Navigation
// (count), rendering (labels/icons), and activation all index into it, so they
// can never drift apart — which is what previously caused selection misfires
// (carousel last-item unreachable, classic list "Settings" opening File
// Transfer, etc.). Themes only render what they are handed.
//
// The enum is also the vocabulary for the Extras submenu (see HomeExtras.h):
// Todo/Anki/Notes/Trmnl/Plugins/ClaudeBridge are reachable via
// `HomeMenuId::Extras` rather than appearing in `menuModel` themselves, but
// they keep the same ids so labels, icons, and activateMenuId() stay single-
// sourced across both levels.
enum class HomeMenuId : uint8_t {
  ContinueReading,  // classic list "book card" (slot 0 when a book is open)
  OpenBook,         // carousel: open the centered book
  MyLibrary,
#if ENABLE_BOOKS_TAB_UI
  BooksTab,
#endif
  Library,
  Opds,
  Extras,  // submenu tile; the six ids below live inside it, not in menuModel
  Todo,
  Anki,
  Notes,
  Trmnl,  // foreground view of the last-fetched Terminus/TRMNL dashboard
  Bookmarks,
  FileTransfer,
#if ENABLE_POKEMON_PARTY
  AssignPokemon,  // Pokémon-party theme only: offline assign of a team member to a book
#endif
  Settings,
  Plugins,
  ClaudeBridge,
};

class HomeActivity final : public Activity {
 public:
  static constexpr int kMaxCachedBooks = 3;

 private:
  ButtonNavigator buttonNavigator;
  int selectorIndex = 0;
  int selectedMenuIndex = 0;
  int selectedBookIndex = 0;
  // Single ordered source of truth for the Home menu (see HomeMenuId). Rebuilt
  // for the current nav mode in buildMenuModel(); every consumer indexes it.
  std::vector<HomeMenuId> menuModel;
#if ENABLE_BOOKMARKS
  bool hasBookmarks = false;
  void onBookmarksOpen();
#endif

  bool recentsLoading = false;
  bool recentsLoaded = false;
  bool inButtonGrid = false;
  bool firstRenderDone = false;
  bool hasOpdsServers = false;
  bool hasCoverImage = false;
  bool hasContinueReading = false;
  bool updateRequired = false;

  // Carousel state (zero-heap direct blit + dirty-chrome menu redraw)
  int lastCarouselBookIndex = 0;
  int carouselFramebufferCenterIdx = -1;
  bool carouselFramebufferInCarouselRow = false;
  bool coverDecodePending = false;
  bool bookProgressCached = false;
  std::array<float, kMaxCachedBooks> cachedBookProgress{};

  // Static PackBits-compressed cover cache for non-carousel themes — reused while
  // Home is active; freed on exit or HeapReclaimRegistry pressure.
  static bool coverRendered;
  static bool coverBufferStored;
  static uint8_t* coverBuffer;
  static size_t coverBufferCompressedSize;
  static size_t coverBufferRawSize;
  static std::vector<std::string> coverCacheBookPaths;
  // Width of the classic-list book card, derived from the cover's aspect ratio
  // on first render. Static so it persists with the static cover buffer above:
  // the buffer-restore selection overlay hugs the same rect the cover was drawn
  // into, even on a fresh HomeActivity instance reusing the cache (0 = no cover
  // / full-box fallback).
  static int classicCoverCardWidth;

  std::string lastBookTitle;
  std::string lastBookAuthor;
  std::string coverBmpPath;
  float currentBookProgressPercent = -1.0f;
  std::vector<RecentBook> recentBooks;
  void onContinueReading();
  void onMyLibraryOpen();
#if ENABLE_BOOKS_TAB_UI
  void onBooksTabOpen();
#endif
  void onLibraryOpen();
  void onNotesOpen();
  void onSettingsOpen();
  void onFileTransferOpen();
#if ENABLE_POKEMON_PARTY
  void onAssignPokemonOpen();
  bool handlePokemonPartySpriteRefresh();
  int pokemonSpriteRefreshRetries = 0;
  uint32_t pokemonSpriteCacheFingerprint = 0;
  PokemonPartySprites::SyncResult cachedPartySyncResult;
  bool retrySyncPending = false;
  void runPartySpritesSync();
#endif
  void onOpdsBrowserOpen();
  // Opens the Extras submenu. Selection comes back as a ListPickerResult and is
  // activated from the result handler, i.e. once Home is the current activity
  // again — activating from inside the submenu would push the launched activity
  // onto the wrong parent.
  void onExtrasOpen();
  void onTodoOpen();
  void onAnkiOpen();
  void onTrmnlOpen();
  void onPluginsOpen();

  // Static because every member it touches is static; instance-style calls at
  // the existing call sites still compile. Being static is what lets
  // releaseCoverCache() reuse it with no Home instance alive.
  static void freeCoverBuffer();  // Free the stored cover buffer
  bool isCoverCacheValid(int coverHeight, bool usesDualSizeCoverThumbs) const;
  void loadBookProgress();

 protected:
  bool storeCoverBuffer();    // Store frame buffer for cover image
  bool restoreCoverBuffer();  // Restore frame buffer from stored cover
  void loadRecentBooks();
  void loadRecentCovers(int coverHeight);
  void openSelectedBook();
  void openCenteredBook();   // carousel: activate the centered book
  void buildMenuModel();     // (re)build menuModel
  void populateMenuModel();  // fills menuModel for the current nav mode (no signature)
  bool isPokemonPartyHomeMode() const;
  void activateMenuId(HomeMenuId id);
  std::string menuIdLabel(HomeMenuId id, bool gridStyle = false) const;
  UIIcon menuIdIcon(HomeMenuId id) const;
  bool drawCoverAt(const std::string& coverPath, int x, int y, int width, int height) const;

  static std::string fallbackTitleFromPath(const std::string& path);
  static std::string fallbackAuthor(const RecentBook& book);

 public:
  explicit HomeActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Home", renderer, mappedInput) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool blocksBackgroundServer() override;

  // Publishes Home's two SD-rebuildable caches to the HeapReclaimRegistry so the
  // background server can reclaim them instead of failing to start. Idempotent;
  // called from onEnter() on first entry. Both releases act on static/singleton
  // state, so they remain valid after this instance is deleted.
  static void registerHeapReclaim();

  // Drops the cached composed framebuffer AND clears coverRendered, so the next
  // render redraws rather than restoring nothing. Static because every member it
  // touches is static — correct with no Home instance alive.
  static void releaseCoverCache();
};
