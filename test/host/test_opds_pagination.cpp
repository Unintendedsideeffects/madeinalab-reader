#include <set>
#include <string>

#include "doctest/doctest.h"
#include "util/OpdsPagination.h"

TEST_CASE("OpdsPagination - truncated page 1 continues at exact unread offset with smaller size") {
  const std::string next =
      OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/api/v1/opds/catalog?page=1&size=50", 15,
                                                     "https://example.invalid/api/v1/opds/catalog?page=2&size=50");
  CHECK(next == "https://example.invalid/api/v1/opds/catalog?page=2&size=15");
}

TEST_CASE("OpdsPagination - truncated page > 1 picks divisor of size so zero books are skipped") {
  // Page 2 of size 50 covers offsets 50..99. Truncated at 25 entries -> next unread is 75.
  // 25 divides 50 -> newSize=25, page=(75/25)+1=4 -> covers 75..99 with zero overlap and zero skip.
  const std::string exact =
      OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/api/v1/opds/catalog?page=2&size=50", 25,
                                                     "https://example.invalid/api/v1/opds/catalog?page=3&size=50");
  CHECK(exact == "https://example.invalid/api/v1/opds/catalog?page=4&size=25");

  // Truncated at 15 entries on page 2 of size 50 -> next unread is 65.
  // Largest divisor of 50 <= 15 is 10 -> page=(65/10)+1=7 -> covers 60..69 (0 skipped).
  const std::string aligned =
      OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/api/v1/opds/catalog?page=2&size=50", 15,
                                                     "https://example.invalid/api/v1/opds/catalog?page=3&size=50");
  CHECK(aligned == "https://example.invalid/api/v1/opds/catalog?page=7&size=10");
}

TEST_CASE("OpdsPagination - preserves unrelated query params and handles missing page param") {
  const std::string preserved = OpdsPagination::buildTruncationContinuationUrl(
      "https://example.invalid/opds?sort=recent&page=1&size=50&q=design", 20, "");
  CHECK(preserved == "https://example.invalid/opds?sort=recent&page=2&size=20&q=design");

  const std::string implicitPage =
      OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/opds?size=50", 20, "");
  CHECK(implicitPage == "https://example.invalid/opds?size=20&page=2");
}

TEST_CASE("OpdsPagination - falls back to server rel=next when no size param or not mid-page") {
  CHECK(OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/opds/all", 15,
                                                       "https://example.invalid/opds/all?cursor=abc") ==
        "https://example.invalid/opds/all?cursor=abc");
  CHECK(OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/opds?page=1&size=50", 50,
                                                       "https://example.invalid/opds?page=2&size=50") ==
        "https://example.invalid/opds?page=2&size=50");
  CHECK(OpdsPagination::buildTruncationContinuationUrl("https://example.invalid/opds?page=1&size=50", 0,
                                                       "https://example.invalid/opds?page=2&size=50") ==
        "https://example.invalid/opds?page=2&size=50");
}

TEST_CASE("OpdsPagination - full catalog reachability under forced mid-page truncation") {
  // Simulate a 120-book server where each HTTP fetch truncates at 15 entries.
  // Starting from catalog?page=1&size=50, following continuation links must
  // visit every single book index 0..119 with zero gaps.
  constexpr size_t kCatalogSize = 120;
  constexpr size_t kTruncCap = 15;
  std::set<size_t> seenBooks;

  std::string url = "https://example.invalid/api/v1/opds/catalog?page=1&size=50";
  for (int step = 0; step < 30 && !url.empty(); ++step) {
    // Parse page & size from url
    size_t page = 1;
    size_t size = 50;
    const size_t q = url.find('?');
    REQUIRE(q != std::string::npos);
    const std::string qs = url.substr(q + 1);
    size_t pos = 0;
    while (pos <= qs.size()) {
      const size_t amp = qs.find('&', pos);
      const std::string tok = (amp == std::string::npos) ? qs.substr(pos) : qs.substr(pos, amp - pos);
      const size_t eq = tok.find('=');
      if (eq != std::string::npos) {
        const std::string k = tok.substr(0, eq);
        const std::string v = tok.substr(eq + 1);
        if (k == "page") page = static_cast<size_t>(std::stoul(v));
        if (k == "size") size = static_cast<size_t>(std::stoul(v));
      }
      if (amp == std::string::npos) break;
      pos = amp + 1;
    }

    const size_t start = (page - 1) * size;
    if (start >= kCatalogSize) break;
    const size_t availableOnPage = std::min(size, kCatalogSize - start);
    const bool truncated = availableOnPage > kTruncCap;
    const size_t delivered = truncated ? kTruncCap : availableOnPage;
    for (size_t i = 0; i < delivered; ++i) {
      seenBooks.insert(start + i);
    }

    const std::string serverNext =
        (start + size < kCatalogSize)
            ? ("https://example.invalid/api/v1/opds/catalog?page=" + std::to_string(page + 1) +
               "&size=" + std::to_string(size))
            : "";
    url = truncated ? OpdsPagination::buildTruncationContinuationUrl(url, delivered, serverNext) : serverNext;
  }

  CHECK(seenBooks.size() == kCatalogSize);
  for (size_t i = 0; i < kCatalogSize; ++i) {
    CHECK(seenBooks.count(i) == 1);
  }
}
