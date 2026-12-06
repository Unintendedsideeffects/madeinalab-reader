#include <cstdint>
#include <string>

#include "Epub/BookMetadataCache.h"
#include "HalStorage.h"
#include "Serialization.h"
#include "doctest/doctest.h"

namespace {

// Writes a book.bin with the given header values and raw metadata-length prefix for the title.
// Layout: version, lutOffset, spineCount, tocCount, 5 length-prefixed strings, deflated flag, LUT.
void writeBook(const char* dir, const uint32_t lutOffset, const uint16_t spineCount, const uint16_t tocCount,
               const uint32_t titleLen, const size_t lutBytes) {
  Storage.mkdir(dir);
  HalFile file;
  REQUIRE(Storage.openFileForWrite("TEST", (std::string(dir) + "/book.bin").c_str(), file));
  serialization::writePod(file, BookMetadataCache::kFormatVersion);
  serialization::writePod(file, lutOffset);
  serialization::writePod(file, spineCount);
  serialization::writePod(file, tocCount);
  serialization::writePod(file, titleLen);
  const std::string title(titleLen < 64 ? titleLen : 0, 't');
  file.write(title.data(), title.size());
  for (int i = 0; i < 4; ++i) serialization::writePod(file, static_cast<uint32_t>(0));
  serialization::writePod(file, static_cast<uint8_t>(0));
  const std::string lut(lutBytes, '\0');
  file.write(lut.data(), lut.size());
}

constexpr uint32_t kHeader = 1 + 4 + 2 + 2;

}  // namespace

TEST_CASE("BookMetadataCache::load accepts a consistent book.bin") {
  Storage.reset();
  // title(4 + 3) + 4 empty strings(16) + flag(1)
  writeBook("/bmc_ok", kHeader + 7 + 16 + 1, 1, 1, 3, 8);
  BookMetadataCache cache("/bmc_ok");
  CHECK(cache.load());
}

TEST_CASE("BookMetadataCache::load rejects and removes a LUT that runs past the file") {
  Storage.reset();
  writeBook("/bmc_lut", kHeader + 7 + 16 + 1, 1000, 1000, 3, 8);
  BookMetadataCache cache("/bmc_lut");
  CHECK_FALSE(cache.load());
  CHECK_FALSE(Storage.exists("/bmc_lut/book.bin"));
}

TEST_CASE("BookMetadataCache::load rejects a garbage lutOffset") {
  Storage.reset();
  writeBook("/bmc_off", 0x7FFFFFFFu, 1, 1, 3, 8);
  BookMetadataCache cache("/bmc_off");
  CHECK_FALSE(cache.load());
  CHECK_FALSE(Storage.exists("/bmc_off/book.bin"));
}

TEST_CASE("BookMetadataCache::load rejects a field length running into the flag byte") {
  Storage.reset();
  // Title claims 40 bytes but the LUT starts after only 3 + prefixes.
  writeBook("/bmc_len", kHeader + 7 + 16 + 1, 1, 1, 40, 8);
  BookMetadataCache cache("/bmc_len");
  CHECK_FALSE(cache.load());
  CHECK_FALSE(Storage.exists("/bmc_len/book.bin"));
}
