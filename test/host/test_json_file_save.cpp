#include <Arduino.h>
#include <ArduinoJson.h>

#include <string>

#include "JsonSettingsIO.h"
#include "doctest/doctest.h"
#include "src/util/JsonFileSave.h"
#include "test/mock/HalStorage.h"

#ifdef JSON_FILE_SAVE_TEST_STANDALONE
MockESP ESP;
#endif

namespace {

constexpr const char* kTestPath = "/.crosspoint/test_store.json";
constexpr const char* kTestTmpPath = "/.crosspoint/test_store.json.tmp";
constexpr const char* kOriginalPayload = R"({"status":"original","count":42})";

struct JsonFileSaveFixture {
  JsonFileSaveFixture() {
    Storage.reset();
    ESP.reset();
  }
  ~JsonFileSaveFixture() {
    Storage.reset();
    ESP.reset();
  }
};

class FailingAllocator : public ArduinoJson::Allocator {
 public:
  void* allocate(size_t) override { return nullptr; }
  void deallocate(void*) override {}
  void* reallocate(void*, size_t) override { return nullptr; }
};

JsonDocument makeSmallDoc() {
  JsonDocument doc;
  doc["name"] = "CrossPoint";
  doc["page"] = 7;
  doc["dark"] = true;
  return doc;
}

JsonDocument makeLargeDoc() {
  JsonDocument doc;
  doc["version"] = 1;
  JsonArray items = doc["items"].to<JsonArray>();
  for (int i = 0; i < 40; ++i) {
    JsonObject obj = items.add<JsonObject>();
    obj["index"] = i;
    obj["path"] = "/books/library/author_" + std::to_string(i) + "/volume_" + std::to_string(i) + ".epub";
    obj["title"] = "Long Book Title Number " + std::to_string(i);
    obj["author"] = "Example Author " + std::to_string(i);
  }
  return doc;
}

std::string serializeToStdString(const JsonDocument& doc) {
  std::string out;
  serializeJson(doc, out);
  return out;
}

}  // namespace

TEST_CASE("json_file_save matches serializeJson for small and >2KB documents") {
  JsonFileSaveFixture fixture;

  const JsonDocument smallDoc = makeSmallDoc();
  const std::string expectedSmall = serializeToStdString(smallDoc);
  REQUIRE(expectedSmall.size() < 512);

  REQUIRE(json_file_save::save(smallDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == expectedSmall);

  const JsonDocument largeDoc = makeLargeDoc();
  const std::string expectedLarge = serializeToStdString(largeDoc);
  REQUIRE(expectedLarge.size() > 2048);

  HalFile::resetIoCounters();
  REQUIRE(json_file_save::save(largeDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == expectedLarge);
  // BufferedWriter batches writes in 512-byte chunks instead of per-token writes.
  CHECK(HalFile::writeCalls() <= static_cast<int>((expectedLarge.size() + 511) / 512) + 2);
}

TEST_CASE("json_file_save first-ever save works with no existing file") {
  JsonFileSaveFixture fixture;
  constexpr const char* kFreshPath = "/.crosspoint/fresh.json";
  constexpr const char* kFreshTmpPath = "/.crosspoint/fresh.json.tmp";

  CHECK_FALSE(Storage.exists(kFreshPath));
  const JsonDocument doc = makeSmallDoc();
  const std::string expected = serializeToStdString(doc);

  REQUIRE(json_file_save::save(doc, kFreshPath, "TEST"));
  CHECK(Storage.exists(kFreshPath));
  CHECK_FALSE(Storage.exists(kFreshTmpPath));
  CHECK(std::string(Storage.readFile(kFreshPath).c_str()) == expected);
}

TEST_CASE("json_file_save rejects empty path and overlong path without touching disk") {
  JsonFileSaveFixture fixture;
  REQUIRE(Storage.writeFile(kTestPath, kOriginalPayload));
  const JsonDocument doc = makeSmallDoc();

  CHECK_FALSE(json_file_save::save(doc, nullptr, "TEST"));
  CHECK_FALSE(json_file_save::save(doc, "", "TEST"));

  const std::string overlongPath = "/" + std::string(300, 'a') + ".json";
  CHECK_FALSE(json_file_save::save(doc, overlongPath.c_str(), "TEST"));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);
  CHECK_FALSE(Storage.exists(kTestTmpPath));
}

TEST_CASE("json_file_save refuses overflowed JsonDocument and leaves existing file intact") {
  JsonFileSaveFixture fixture;
  REQUIRE(Storage.writeFile(kTestPath, kOriginalPayload));

  FailingAllocator failingAlloc;
  JsonDocument overflowDoc(&failingAlloc);
  overflowDoc["key"] = "value";
  REQUIRE(overflowDoc.overflowed());

  CHECK_FALSE(json_file_save::save(overflowDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);
}

TEST_CASE("json_file_save failed write leaves existing file intact and removes tmp") {
  JsonFileSaveFixture fixture;
  REQUIRE(Storage.writeFile(kTestPath, kOriginalPayload));

  // Small document: all bytes buffer in RAM until flush(), so a write failure
  // exercises the flush()/failed() check even when serializeJson returned full length.
  const JsonDocument smallDoc = makeSmallDoc();
  HalFile::failNextWrites(1);
  CHECK_FALSE(json_file_save::save(smallDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);

  // Large document (>2KB): write fails mid-stream before serialization finishes.
  const JsonDocument largeDoc = makeLargeDoc();
  HalFile::failNextWrites(1);
  CHECK_FALSE(json_file_save::save(largeDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);
}

TEST_CASE("json_file_save short write leaves existing file intact and removes tmp") {
  JsonFileSaveFixture fixture;
  REQUIRE(Storage.writeFile(kTestPath, kOriginalPayload));

  // Small document short write on final flush.
  const JsonDocument smallDoc = makeSmallDoc();
  HalFile::shortNextWrites(1);
  CHECK_FALSE(json_file_save::save(smallDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);

  // Large document short write mid-stream.
  const JsonDocument largeDoc = makeLargeDoc();
  HalFile::shortNextWrites(1);
  CHECK_FALSE(json_file_save::save(largeDoc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);
}

TEST_CASE("json_file_save open, sync, and close failures leave existing file intact and remove tmp") {
  JsonFileSaveFixture fixture;
  REQUIRE(Storage.writeFile(kTestPath, kOriginalPayload));
  const JsonDocument doc = makeLargeDoc();

  Storage.failNextOpensForWrite(1);
  CHECK_FALSE(json_file_save::save(doc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);

  HalFile::failNextSyncs(1);
  CHECK_FALSE(json_file_save::save(doc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);

  HalFile::failNextCloses(1);
  CHECK_FALSE(json_file_save::save(doc, kTestPath, "TEST"));
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == kOriginalPayload);
}

TEST_CASE("json_file_save failed rename leaves complete tmp that recoverInterruptedSave restores") {
  JsonFileSaveFixture fixture;
  REQUIRE(Storage.writeFile(kTestPath, kOriginalPayload));

  const JsonDocument doc = makeLargeDoc();
  const std::string expected = serializeToStdString(doc);

  Storage.failNextRenames(1);
  CHECK_FALSE(json_file_save::save(doc, kTestPath, "TEST"));
  CHECK_FALSE(Storage.exists(kTestPath));
  REQUIRE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestTmpPath).c_str()) == expected);

  JsonSettingsIO::recoverInterruptedSave(kTestPath, "TEST");
  CHECK(Storage.exists(kTestPath));
  CHECK_FALSE(Storage.exists(kTestTmpPath));
  CHECK(std::string(Storage.readFile(kTestPath).c_str()) == expected);
}
