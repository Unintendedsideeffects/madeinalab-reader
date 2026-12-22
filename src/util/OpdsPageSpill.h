#pragma once

#include <OpdsParser.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace opds_page_spill {

constexpr const char* kDefaultPath = "/.crosspoint/opds_page.tmp";
constexpr uint32_t kMagic = 0x5350444Fu;  // "OPDS"
constexpr uint16_t kVersion = 1;
// Parser entry cap (62) plus Prev/Next navigation rows (2).
constexpr size_t kMaxEntries = 64;
constexpr size_t kMaxStringBytes = 1024;

struct PageState {
  std::vector<OpdsEntry> entries;
  int selectorIndex = 0;
  bool catalogTruncated = false;
  bool showingCachedCatalog = false;
};

bool save(const PageState& state, const char* path = kDefaultPath);
bool save(const std::vector<OpdsEntry>& entries, int selectorIndex, bool catalogTruncated, bool showingCachedCatalog,
          const char* path = kDefaultPath);
bool load(PageState& out, const char* path = kDefaultPath);
void remove(const char* path = kDefaultPath);

}  // namespace opds_page_spill
