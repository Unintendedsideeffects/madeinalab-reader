#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "src/util/FavoritesStore.h"
#include "test/mock/HalStorage.h"

namespace {
constexpr const char* kFavoritesPath = "/.crosspoint/favorites.json";
constexpr const char* kFavoritesTmpPath = "/.crosspoint/favorites.json.tmp";
constexpr const char* kFavoritesBakPath = "/.crosspoint/favorites.json.bak";

struct FavoritesTestFixture {
  FavoritesTestFixture() { Storage.reset(); }
  ~FavoritesTestFixture() { Storage.reset(); }
};
}  // namespace

TEST_CASE("favorites store corrupt file leaves file untouched across add, remove, toggle, and updatePath") {
  FavoritesTestFixture fixture;
  const std::string corrupt = "{not valid json";
  REQUIRE(Storage.writeFile(kFavoritesPath, corrupt.c_str()));

  std::vector<FavoriteBook> books;
  CHECK_FALSE(FAVORITES.loadSnapshot(books));
  CHECK(books.empty());

  const int writesBefore = HalFile::writeCalls();
  CHECK_FALSE(FAVORITES.addBook("/books/new.epub", "New Book", "Author"));
  CHECK_FALSE(FAVORITES.removeBook("/books/new.epub"));
  CHECK_FALSE(FAVORITES.toggleBook("/books/new.epub", "New Book", "Author"));
  CHECK_FALSE(FAVORITES.updatePath("/books/new.epub", "/Read/new.epub"));
  CHECK_FALSE(FAVORITES.isFavorite("/books/new.epub"));
  CHECK(HalFile::writeCalls() == writesBefore);
  CHECK(std::string(Storage.readFile(kFavoritesPath).c_str()) == corrupt);
}

TEST_CASE("favorites store rejects malformed schema and transient read failure without overwriting") {
  FavoritesTestFixture fixture;
  const std::string badSchema = R"({"books":"not-an-array"})";
  REQUIRE(Storage.writeFile(kFavoritesPath, badSchema.c_str()));

  CHECK_FALSE(FAVORITES.addBook("/books/a.epub", "A", "Author"));
  CHECK(std::string(Storage.readFile(kFavoritesPath).c_str()) == badSchema);

  // Valid file on disk, but the read fails transiently: must not overwrite it.
  Storage.reset();
  const std::string validJson = R"({"books":[{"path":"/books/existing.epub","title":"Existing","author":"Auth"}]})";
  REQUIRE(Storage.writeFile(kFavoritesPath, validJson.c_str()));

  Storage.failNextReads(1);
  CHECK_FALSE(FAVORITES.addBook("/books/second.epub", "Second", "Auth 2"));
  CHECK(std::string(Storage.readFile(kFavoritesPath).c_str()) == validJson);

  // Once reads succeed again, existing entries are preserved when adding.
  CHECK(FAVORITES.addBook("/books/second.epub", "Second", "Auth 2"));
  std::vector<FavoriteBook> books;
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 2);
  CHECK(books[0].path == "/books/second.epub");
  CHECK(books[1].path == "/books/existing.epub");
}

TEST_CASE("favorites store missing file allows add, toggle, and returns independent snapshot copies") {
  FavoritesTestFixture fixture;
  CHECK_FALSE(Storage.exists(kFavoritesPath));

  std::vector<FavoriteBook> emptySnap;
  CHECK(FAVORITES.loadSnapshot(emptySnap));
  CHECK(emptySnap.empty());

  CHECK(FAVORITES.addBook("books/dune.epub/", "Dune", "Frank Herbert"));
  CHECK(FAVORITES.isFavorite("/books/dune.epub"));

  std::vector<FavoriteBook> snap;
  REQUIRE(FAVORITES.loadSnapshot(snap));
  REQUIRE(snap.size() == 1);
  CHECK(snap[0].path == "/books/dune.epub");
  CHECK(snap[0].title == "Dune");
  CHECK(snap[0].author == "Frank Herbert");

  // Toggle removes an existing favorite without invalidating an already taken snapshot copy.
  CHECK(FAVORITES.toggleBook("/books/dune.epub"));
  CHECK_FALSE(FAVORITES.isFavorite("/books/dune.epub"));
  CHECK(snap.size() == 1);
  CHECK(snap[0].title == "Dune");

  // Toggle adds a missing favorite and derives title from filename when omitted.
  CHECK(FAVORITES.toggleBook("/books/dune.epub", "", "Frank Herbert"));
  std::vector<FavoriteBook> afterToggle;
  REQUIRE(FAVORITES.loadSnapshot(afterToggle));
  REQUIRE(afterToggle.size() == 1);
  CHECK(afterToggle[0].path == "/books/dune.epub");
  CHECK(afterToggle[0].title == "dune");
  CHECK(afterToggle[0].author == "Frank Herbert");
}

TEST_CASE("favorites store enforces the 64-entry cap") {
  FavoritesTestFixture fixture;
  for (size_t i = 0; i < FavoritesStore::MAX_FAVORITES; ++i) {
    const std::string path = "/books/book_" + std::to_string(i) + ".epub";
    REQUIRE(FAVORITES.addBook(path, "Book " + std::to_string(i), "Author"));
  }
  std::vector<FavoriteBook> books;
  REQUIRE(FAVORITES.loadSnapshot(books));
  CHECK(books.size() == FavoritesStore::MAX_FAVORITES);

  const int writesAtCap = HalFile::writeCalls();
  CHECK_FALSE(FAVORITES.addBook("/books/book_64.epub", "Overflow", "Author"));
  CHECK_FALSE(FAVORITES.toggleBook("/books/book_64.epub", "Overflow", "Author"));
  CHECK(HalFile::writeCalls() == writesAtCap);
  CHECK_FALSE(FAVORITES.isFavorite("/books/book_64.epub"));
  REQUIRE(FAVORITES.loadSnapshot(books));
  CHECK(books.size() == FavoritesStore::MAX_FAVORITES);

  REQUIRE(FAVORITES.removeBook("/books/book_0.epub"));
  CHECK(FAVORITES.addBook("/books/book_64.epub", "Book 64", "Author"));
  REQUIRE(FAVORITES.loadSnapshot(books));
  CHECK(books.size() == FavoritesStore::MAX_FAVORITES);
  CHECK(FAVORITES.isFavorite("/books/book_64.epub"));
}

TEST_CASE("favorites store updatePath handles hits and misses without unnecessary reads or writes") {
  FavoritesTestFixture fixture;

  // Miss when file (and .tmp/.bak) does not exist: zero reads, zero writes.
  CHECK_FALSE(FAVORITES.updatePath("/books/missing.epub", "/Read/missing.epub"));
  CHECK(Storage.openFileForReadCount() == 0);
  CHECK(HalFile::writeCalls() == 0);
  CHECK_FALSE(Storage.exists(kFavoritesPath));

  // Add one favorite so the file exists on disk.
  REQUIRE(FAVORITES.addBook("/books/fav.epub", "Favorite Title", "Favorite Author"));
  const int writesAfterAdd = HalFile::writeCalls();

  // Miss when file exists: does not write.
  CHECK_FALSE(FAVORITES.updatePath("/books/other.epub", "/Read/other.epub"));
  CHECK(HalFile::writeCalls() == writesAfterAdd);

  // Hit updates disk while preserving metadata.
  CHECK(FAVORITES.updatePath("/books/fav.epub", "/Read/fav.epub"));
  std::vector<FavoriteBook> loaded;
  REQUIRE(FAVORITES.loadSnapshot(loaded));
  REQUIRE(loaded.size() == 1);
  CHECK(loaded[0].path == "/Read/fav.epub");
  CHECK(loaded[0].title == "Favorite Title");
  CHECK(loaded[0].author == "Favorite Author");

  // Second hit chains cleanly.
  CHECK(FAVORITES.updatePath("/Read/fav.epub", "/Archive/fav.epub"));
  REQUIRE(FAVORITES.loadSnapshot(loaded));
  REQUIRE(loaded.size() == 1);
  CHECK(loaded[0].path == "/Archive/fav.epub");
  CHECK(loaded[0].title == "Favorite Title");

  // Moving onto an existing favorite path deduplicates cleanly.
  REQUIRE(FAVORITES.addBook("/books/second.epub", "Second", "Author"));
  CHECK(FAVORITES.updatePath("/books/second.epub", "/Archive/fav.epub"));
  REQUIRE(FAVORITES.loadSnapshot(loaded));
  REQUIRE(loaded.size() == 1);
  CHECK(loaded[0].path == "/Archive/fav.epub");

  // Interrupted .tmp file without main file is still recovered and updated by updatePath.
  REQUIRE(Storage.rename(kFavoritesPath, kFavoritesTmpPath));
  CHECK(FAVORITES.updatePath("/Archive/fav.epub", "/Done/fav.epub"));
  REQUIRE(FAVORITES.loadSnapshot(loaded));
  REQUIRE(loaded.size() == 1);
  CHECK(loaded[0].path == "/Done/fav.epub");
}

TEST_CASE("favorites store preserves previous favorites on disk when saving fails") {
  FavoritesTestFixture fixture;
  REQUIRE(FAVORITES.addBook("/books/keep.epub", "Keep", "Author"));

  std::vector<FavoriteBook> books;

  // Write failure on addBook leaves disk intact.
  HalFile::failNextWrites(1);
  CHECK_FALSE(FAVORITES.addBook("/books/doomed.epub", "Doomed", "Nobody"));
  CHECK_FALSE(Storage.exists(kFavoritesTmpPath));
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 1);
  CHECK(books[0].path == "/books/keep.epub");

  // Write failure on removeBook leaves disk intact.
  HalFile::failNextWrites(1);
  CHECK_FALSE(FAVORITES.removeBook("/books/keep.epub"));
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 1);
  CHECK(books[0].path == "/books/keep.epub");

  // Write failure on toggleBook leaves disk intact.
  HalFile::failNextWrites(1);
  CHECK_FALSE(FAVORITES.toggleBook("/books/keep.epub"));
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 1);
  CHECK(books[0].path == "/books/keep.epub");

  // Write failure on updatePath leaves disk intact.
  HalFile::failNextWrites(1);
  CHECK_FALSE(FAVORITES.updatePath("/books/keep.epub", "/Read/keep.epub"));
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 1);
  CHECK(books[0].path == "/books/keep.epub");

  // Rename failure on addBook leaves the original list recoverable on disk.
  Storage.failNextRenames(1);
  CHECK_FALSE(FAVORITES.addBook("/books/rename_fail.epub", "Rename Fail", "Nobody"));
  CHECK_FALSE(Storage.exists(kFavoritesTmpPath));
  CHECK_FALSE(Storage.exists(kFavoritesBakPath));
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 1);
  CHECK(books[0].path == "/books/keep.epub");

  // Backup recovery restores the previous favorites if a save is interrupted mid-swap.
  REQUIRE(Storage.rename(kFavoritesPath, kFavoritesBakPath));
  REQUIRE(Storage.writeFile(kFavoritesTmpPath, R"({"books":[{"path":"/books/uncommitted.epub"}]})"));
  REQUIRE(FAVORITES.loadSnapshot(books));
  REQUIRE(books.size() == 1);
  CHECK(books[0].path == "/books/keep.epub");
  CHECK_FALSE(Storage.exists(kFavoritesBakPath));
  CHECK_FALSE(Storage.exists(kFavoritesTmpPath));
}
