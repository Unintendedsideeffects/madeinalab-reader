#include <string>
#include <vector>

#include "activities/home/HomeActivity.h"
#include "doctest/doctest.h"

namespace {

RecentBook makeStored(const std::string& path, const std::string& title) {
  return RecentBook{path, title, "Author", "/cover/" + title + ".bmp"};
}

LibraryShelfEntry makeShelf(const std::string& href, const std::string& title) {
  return LibraryShelfEntry{title, "ShelfAuthor", href};
}

}  // namespace

TEST_CASE("mergeRecentBooksWithShelf keeps all entries when total is below cap") {
  const std::vector<RecentBook> stored = {makeStored("/books/a.epub", "A")};
  const std::vector<LibraryShelfEntry> shelf = {makeShelf("/opds/1", "S1"), makeShelf("/opds/2", "S2")};

  const auto merged = home_recents::mergeRecentBooksWithShelf(stored, shelf, 4);

  REQUIRE(merged.size() == 3);
  CHECK(merged[0].path == "/books/a.epub");
  CHECK(merged[0].title == "A");
  CHECK(merged[1].path == "opds:///opds/1");
  CHECK(merged[1].title == "S1");
  CHECK(merged[1].author == "ShelfAuthor");
  CHECK(merged[1].coverBmpPath.empty());
  CHECK(merged[2].path == "opds:///opds/2");
  CHECK(merged[2].title == "S2");
}

TEST_CASE("mergeRecentBooksWithShelf fills exactly to the cap") {
  const std::vector<RecentBook> stored = {makeStored("/books/a.epub", "A"), makeStored("/books/b.epub", "B")};
  const std::vector<LibraryShelfEntry> shelf = {makeShelf("/opds/1", "S1"), makeShelf("/opds/2", "S2")};

  const auto merged = home_recents::mergeRecentBooksWithShelf(stored, shelf, 4);

  REQUIRE(merged.size() == 4);
  CHECK(merged[0].path == "/books/a.epub");
  CHECK(merged[1].path == "/books/b.epub");
  CHECK(merged[2].path == "opds:///opds/1");
  CHECK(merged[3].path == "opds:///opds/2");
}

TEST_CASE("mergeRecentBooksWithShelf stops appending shelf entries above the cap") {
  const std::vector<RecentBook> stored = {makeStored("/books/a.epub", "A"), makeStored("/books/b.epub", "B")};
  const std::vector<LibraryShelfEntry> shelf = {
      makeShelf("/opds/1", "S1"), makeShelf("/opds/2", "S2"), makeShelf("/opds/3", "S3"),
      makeShelf("/opds/4", "S4"), makeShelf("/opds/5", "S5"), makeShelf("/opds/6", "S6"),
  };

  const auto merged = home_recents::mergeRecentBooksWithShelf(stored, shelf, 4);

  REQUIRE(merged.size() == 4);
  CHECK(merged[0].path == "/books/a.epub");
  CHECK(merged[1].path == "/books/b.epub");
  CHECK(merged[2].path == "opds:///opds/1");
  CHECK(merged[3].path == "opds:///opds/2");
}

TEST_CASE("mergeRecentBooksWithShelf appends no shelf entries when stored books already hit or exceed cap") {
  const std::vector<RecentBook> storedAtCap = {
      makeStored("/books/1.epub", "1"),
      makeStored("/books/2.epub", "2"),
      makeStored("/books/3.epub", "3"),
      makeStored("/books/4.epub", "4"),
  };
  const std::vector<LibraryShelfEntry> shelf = {makeShelf("/opds/1", "S1"), makeShelf("/opds/2", "S2")};

  const auto atCap = home_recents::mergeRecentBooksWithShelf(storedAtCap, shelf, 4);
  REQUIRE(atCap.size() == 4);
  CHECK(atCap[3].path == "/books/4.epub");

  auto storedOverCap = storedAtCap;
  storedOverCap.push_back(makeStored("/books/5.epub", "5"));
  const auto overCap = home_recents::mergeRecentBooksWithShelf(storedOverCap, shelf, 4);
  REQUIRE(overCap.size() == 4);
  CHECK(overCap[3].path == "/books/4.epub");
}

TEST_CASE("mergeRecentBooksWithShelf handles empty stored list and non-positive caps") {
  const std::vector<LibraryShelfEntry> shelf = {
      makeShelf("/opds/1", "S1"),
      makeShelf("/opds/2", "S2"),
      makeShelf("/opds/3", "S3"),
  };

  const auto shelfOnly = home_recents::mergeRecentBooksWithShelf({}, shelf, 2);
  REQUIRE(shelfOnly.size() == 2);
  CHECK(shelfOnly[0].path == "opds:///opds/1");
  CHECK(shelfOnly[1].path == "opds:///opds/2");

  CHECK(home_recents::mergeRecentBooksWithShelf({}, shelf, 0).empty());
  CHECK(home_recents::mergeRecentBooksWithShelf({}, shelf, -3).empty());
}

TEST_CASE("selectBookIndexAfterReload reselects matching path or clamps fallback index") {
  const std::vector<RecentBook> reloaded = {
      makeStored("/books/a.epub", "A"),
      makeStored("/books/b.epub", "B"),
      makeStored("/books/c.epub", "C"),
  };

  CHECK(home_recents::selectBookIndexAfterReload(reloaded, "/books/b.epub", 0) == 1);
  CHECK(home_recents::selectBookIndexAfterReload(reloaded, "/books/c.epub", 1) == 2);
  CHECK(home_recents::selectBookIndexAfterReload(reloaded, "/books/missing.epub", 1) == 1);
  CHECK(home_recents::selectBookIndexAfterReload(reloaded, "/books/missing.epub", 5) == 2);
  CHECK(home_recents::selectBookIndexAfterReload(reloaded, "/books/missing.epub", -2) == 0);
  CHECK(home_recents::selectBookIndexAfterReload({}, "/books/missing.epub", 2) == 0);
}
