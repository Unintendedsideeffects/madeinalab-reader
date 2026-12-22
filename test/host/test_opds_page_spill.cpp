#include <HalStorage.h>
#include <OpdsParser.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "util/OpdsPageSpill.h"

namespace {

void writeRawFile(const char* path, const std::vector<uint8_t>& bytes) {
  HalFile file;
  REQUIRE(Storage.openFileForWrite("TEST", path, file));
  if (!bytes.empty()) {
    REQUIRE(file.write(bytes.data(), bytes.size()) == bytes.size());
  }
  file.close();
}

std::vector<uint8_t> readRawFile(const char* path) {
  HalFile file;
  REQUIRE(Storage.openFileForRead("TEST", path, file));
  std::vector<uint8_t> out(file.size());
  if (!out.empty()) {
    REQUIRE(file.read(out.data(), out.size()) == out.size());
  }
  file.close();
  return out;
}

template <typename T>
void appendPod(std::vector<uint8_t>& buf, const T& val) {
  const auto* p = reinterpret_cast<const uint8_t*>(&val);
  buf.insert(buf.end(), p, p + sizeof(T));
}

std::vector<uint8_t> makeHeader(const uint32_t magic, const uint16_t version, const uint8_t flags,
                                const int32_t selectorIndex, const uint32_t count) {
  std::vector<uint8_t> buf;
  appendPod(buf, magic);
  appendPod(buf, version);
  appendPod(buf, flags);
  appendPod(buf, selectorIndex);
  appendPod(buf, count);
  return buf;
}

}  // namespace

TEST_CASE("OpdsPageSpill round-trips 52 entries with UTF-8 and empty fields") {
  Storage.reset();

  opds_page_spill::PageState original;
  original.selectorIndex = 27;
  original.catalogTruncated = true;
  original.showingCachedCatalog = false;

  original.entries.push_back(OpdsEntry{OpdsEntryType::NAVIGATION, "Previous Page", "", "/opds/page/1", ""});
  for (int i = 0; i < 50; ++i) {
    OpdsEntry entry;
    entry.type = OpdsEntryType::BOOK;
    entry.title = (i % 3 == 0) ? ("Café Résumé — 日本語 #" + std::to_string(i)) : ("Book " + std::to_string(i));
    entry.author = (i % 4 == 0) ? "" : ("Émile Author " + std::to_string(i));
    entry.href = "/opds/download/" + std::to_string(i) + ".epub";
    entry.id = (i % 5 == 0) ? "" : ("urn:uuid:book-" + std::to_string(i));
    original.entries.push_back(std::move(entry));
  }
  original.entries.push_back(OpdsEntry{OpdsEntryType::NAVIGATION, "Next Page", "", "/opds/page/3", ""});
  REQUIRE(original.entries.size() == 52);

  REQUIRE(opds_page_spill::save(original));
  CHECK(Storage.exists(opds_page_spill::kDefaultPath));

  opds_page_spill::PageState loaded;
  REQUIRE(opds_page_spill::load(loaded));
  CHECK(loaded.selectorIndex == original.selectorIndex);
  CHECK(loaded.catalogTruncated == original.catalogTruncated);
  CHECK(loaded.showingCachedCatalog == original.showingCachedCatalog);
  REQUIRE(loaded.entries.size() == original.entries.size());

  for (size_t i = 0; i < original.entries.size(); ++i) {
    CHECK(loaded.entries[i].type == original.entries[i].type);
    CHECK(loaded.entries[i].title == original.entries[i].title);
    CHECK(loaded.entries[i].author == original.entries[i].author);
    CHECK(loaded.entries[i].href == original.entries[i].href);
    CHECK(loaded.entries[i].id == original.entries[i].id);
  }

  opds_page_spill::remove();
  CHECK_FALSE(Storage.exists(opds_page_spill::kDefaultPath));
}

TEST_CASE("OpdsPageSpill preserves showingCachedCatalog and sentinel href") {
  Storage.reset();

  opds_page_spill::PageState original;
  original.selectorIndex = 0;
  original.catalogTruncated = false;
  original.showingCachedCatalog = true;
  original.entries.push_back(OpdsEntry{OpdsEntryType::NAVIGATION, "Sync", "", "\x01opds-sync", ""});
  original.entries.push_back(OpdsEntry{OpdsEntryType::BOOK, "Cached Book", "", "/dl/1.epub", ""});

  REQUIRE(opds_page_spill::save(original));

  opds_page_spill::PageState loaded;
  REQUIRE(opds_page_spill::load(loaded));
  CHECK(loaded.selectorIndex == 0);
  CHECK_FALSE(loaded.catalogTruncated);
  CHECK(loaded.showingCachedCatalog);
  REQUIRE(loaded.entries.size() == 2);
  CHECK(loaded.entries[0].href == std::string("\x01opds-sync"));
  CHECK(loaded.entries[1].author.empty());
}

TEST_CASE("OpdsPageSpill fails cleanly on missing file") {
  Storage.reset();

  opds_page_spill::PageState out;
  out.selectorIndex = 3;
  out.entries.push_back(OpdsEntry{OpdsEntryType::BOOK, "Keep", "Me", "/keep", "id"});

  CHECK_FALSE(opds_page_spill::load(out));
  // Output is untouched when load fails.
  CHECK(out.selectorIndex == 3);
  CHECK(out.entries.size() == 1);
}

TEST_CASE("OpdsPageSpill rejects truncated files at every boundary") {
  Storage.reset();

  opds_page_spill::PageState original;
  original.selectorIndex = 1;
  original.entries.push_back(OpdsEntry{OpdsEntryType::BOOK, "Title One", "Author One", "/one.epub", "id-1"});
  original.entries.push_back(OpdsEntry{OpdsEntryType::BOOK, "Title Two", "Author Two", "/two.epub", "id-2"});
  REQUIRE(opds_page_spill::save(original));

  const std::vector<uint8_t> full = readRawFile(opds_page_spill::kDefaultPath);
  REQUIRE(full.size() > 20);

  const std::vector<size_t> cutPoints = {0, 1, 3, 4, 5, 14, 15, 16, 20, full.size() / 2, full.size() - 1};
  for (const size_t cut : cutPoints) {
    std::vector<uint8_t> truncated(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(cut));
    writeRawFile(opds_page_spill::kDefaultPath, truncated);
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
  }
}

TEST_CASE("OpdsPageSpill rejects bad magic, version, flags, and entry type") {
  Storage.reset();

  {
    writeRawFile(opds_page_spill::kDefaultPath, makeHeader(0xDEADBEEFu, opds_page_spill::kVersion, 0, 0, 0));
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
  }
  {
    writeRawFile(opds_page_spill::kDefaultPath,
                 makeHeader(opds_page_spill::kMagic, static_cast<uint16_t>(opds_page_spill::kVersion + 1), 0, 0, 0));
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
  }
  {
    writeRawFile(opds_page_spill::kDefaultPath,
                 makeHeader(opds_page_spill::kMagic, opds_page_spill::kVersion, 0x80u, 0, 0));
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
  }
  {
    auto buf = makeHeader(opds_page_spill::kMagic, opds_page_spill::kVersion, 0, 0, 1);
    const uint8_t badType = 2;
    appendPod(buf, badType);
    writeRawFile(opds_page_spill::kDefaultPath, buf);
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
  }
}

TEST_CASE("OpdsPageSpill rejects oversized count and oversized string without large allocation") {
  Storage.reset();

  // Count one above cap and huge bogus count must both fail before allocating entries.
  for (const uint32_t badCount : {static_cast<uint32_t>(opds_page_spill::kMaxEntries + 1), 0x7FFFFFFFu}) {
    writeRawFile(opds_page_spill::kDefaultPath,
                 makeHeader(opds_page_spill::kMagic, opds_page_spill::kVersion, 0, 0, badCount));
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
    CHECK(out.entries.empty());
  }

  // String length one above cap and huge bogus length must fail before resizing string.
  for (const uint32_t badLen : {static_cast<uint32_t>(opds_page_spill::kMaxStringBytes + 1), 0x7FFFFFFFu}) {
    auto buf = makeHeader(opds_page_spill::kMagic, opds_page_spill::kVersion, 0, 0, 1);
    const uint8_t bookType = 1;
    appendPod(buf, bookType);
    appendPod(buf, badLen);
    writeRawFile(opds_page_spill::kDefaultPath, buf);
    opds_page_spill::PageState out;
    CHECK_FALSE(opds_page_spill::load(out));
    CHECK(out.entries.empty());
  }

  // save() enforces the same caps.
  opds_page_spill::PageState tooMany;
  tooMany.entries.resize(opds_page_spill::kMaxEntries + 1);
  CHECK_FALSE(opds_page_spill::save(tooMany));

  opds_page_spill::PageState tooLong;
  tooLong.entries.push_back(
      OpdsEntry{OpdsEntryType::BOOK, std::string(opds_page_spill::kMaxStringBytes + 1, 'a'), "", "/a", ""});
  CHECK_FALSE(opds_page_spill::save(tooLong));
}

TEST_CASE("OpdsPageSpill removes partial file when write fails") {
  Storage.reset();

  opds_page_spill::PageState state;
  state.entries.push_back(OpdsEntry{OpdsEntryType::BOOK, "Book", "Author", "/book.epub", "id"});

  HalFile::failNextWrites(1);
  CHECK_FALSE(opds_page_spill::save(state));
  CHECK_FALSE(Storage.exists(opds_page_spill::kDefaultPath));
}
