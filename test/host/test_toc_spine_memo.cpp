#include <string>

#include "Epub/TocSpineMemo.h"
#include "doctest/doctest.h"

TEST_CASE("TocSpineMemo reuses only the exact successful spine lookup") {
  TocSpineMemo memo;
  size_t searches = 0;
  const auto resolve = [&](const std::string_view href) {
    return memo.lookup(href, [&]() -> int16_t {
      ++searches;
      if (href == "OPS/a/ch.xhtml") return 3;
      if (href == "OPS/b/ch.xhtml") return 9;
      return -1;
    });
  };
  for (int anchor = 0; anchor < 18; ++anchor) CHECK(resolve("OPS/a/ch.xhtml") == 3);
  CHECK(searches == 1U);

  CHECK(resolve("OPS/z/ch.xhtml") == -1);
  CHECK(resolve("OPS/z/ch.xhtml") == -1);
  CHECK(resolve("OPS/a/ch.xhtml") == 3);
  CHECK(resolve("OPS/b/ch.xhtml") == 9);
  CHECK(resolve("OPS/b/ch.xhtml") == 9);
  CHECK(resolve("OPS/a/ch.xhtml") == 3);
  CHECK(searches == 6U);
}

TEST_CASE("TocSpineMemo does not truncate long paths and clears between passes") {
  TocSpineMemo memo;
  const std::string prefix(64, 'p');
  const std::string longer = prefix + 'a';
  CHECK(memo.lookup(prefix, [] { return 3; }) == 3);
  CHECK(memo.lookup(prefix, [] { return 8; }) == 3);
  CHECK(memo.lookup(longer, [] { return 9; }) == 9);
  CHECK(memo.lookup(longer, [] { return 10; }) == 10);
  CHECK(memo.lookup(prefix, [] { return 11; }) == 11);
  memo.clear();
  CHECK(memo.lookup(prefix, [] { return 12; }) == 12);
}
