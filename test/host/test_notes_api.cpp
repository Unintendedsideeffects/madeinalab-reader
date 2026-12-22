#include "HalStorage.h"
#include "doctest/doctest.h"
#include "network/server/NotesApi.h"

TEST_CASE("testNotesEntryRequestValidation") {
  Storage.remove("/notes.txt");

  auto disabled = network::handleNotesEntryRequest(false, "Note");
  CHECK(disabled.statusCode == 404);

  auto invalid = network::handleNotesEntryRequest(true, "\n\t ");
  CHECK(invalid.statusCode == 400);

  auto ok = network::handleNotesEntryRequest(true, "First note");
  CHECK(ok.statusCode == 200);

  auto get = network::handleNotesGetRequest(true);
  CHECK(get.statusCode == 200);
  CHECK(get.body.indexOf("First note") != -1);
}

TEST_CASE("testNotesSaveAcceptsStringsAndObjects") {
  Storage.remove("/notes.txt");

  auto missingBody = network::handleNotesSaveRequest(true, false, "");
  CHECK(missingBody.statusCode == 400);

  auto invalidJson = network::handleNotesSaveRequest(true, true, "{");
  CHECK(invalidJson.statusCode == 400);

  auto missingItems = network::handleNotesSaveRequest(true, true, "{}");
  CHECK(missingItems.statusCode == 400);

  auto save = network::handleNotesSaveRequest(true, true, "{\"items\":[\"One\",{\"text\":\"Two\"}]}");
  CHECK(save.statusCode == 200);

  auto get = network::handleNotesGetRequest(true);
  CHECK(get.statusCode == 200);
  CHECK(get.body.indexOf("One") != -1);
  CHECK(get.body.indexOf("Two") != -1);
  CHECK(Storage.readFile("/notes.txt") == "One\nTwo\n");
}

#include "util/QuickNotesStore.h"

namespace {
struct NotesFixture {
  NotesFixture() {
    Storage.remove("/notes.txt");
    Storage.remove("/notes.txt.tmp");
    Storage.remove("/notes.txt.bak");
    HalFile::resetIoCounters();
  }
  ~NotesFixture() {
    Storage.remove("/notes.txt");
    Storage.remove("/notes.txt.tmp");
    Storage.remove("/notes.txt.bak");
    HalFile::resetIoCounters();
  }
};
}  // namespace

TEST_CASE_FIXTURE(NotesFixture, "Quick notes map action and note rows safely") {
  CHECK(QuickNotesStore::noteIndex(0, 3) == -1);
  CHECK(QuickNotesStore::noteIndex(1, 3) == 0);
  CHECK(QuickNotesStore::noteIndex(3, 3) == 2);
  CHECK(QuickNotesStore::noteIndex(4, 3) == -1);
  CHECK(QuickNotesStore::noteIndex(-1, 3) == -1);
  CHECK(QuickNotesStore::noteIndex(0, 0) == -1);
  QuickNotesStore::Notes notes{"first", "middle", "last"};
  notes.erase(notes.begin() + QuickNotesStore::noteIndex(3, notes.size()));
  CHECK(notes == QuickNotesStore::Notes{"first", "middle"});
  notes.erase(notes.begin() + QuickNotesStore::noteIndex(1, notes.size()));
  CHECK(notes == QuickNotesStore::Notes{"middle"});
}

TEST_CASE_FIXTURE(NotesFixture, "Quick notes preserve a full collection larger than 4KB") {
  using namespace QuickNotesStore;
  Notes original(kMaxNotes, std::string(kMaxNoteLength, 'x'));
  REQUIRE(save(original) == Result::Ok);
  Notes loaded;
  REQUIRE(load(loaded) == Result::Ok);
  CHECK(loaded == original);
  CHECK(network::handleNotesEntryRequest(true, "overflow").statusCode == 409);
  loaded.back() = "edited last";
  REQUIRE(save(loaded, &original) == Result::Ok);
  Notes reloaded;
  REQUIRE(load(reloaded) == Result::Ok);
  CHECK(reloaded == loaded);
}

TEST_CASE_FIXTURE(NotesFixture, "Quick notes reject unsafe reads and stale edits without overwriting") {
  using namespace QuickNotesStore;
  REQUIRE(save({"original"}) == Result::Ok);
  Notes snapshot;
  REQUIRE(load(snapshot) == Result::Ok);
  REQUIRE(prepend("from web") == Result::Ok);
  CHECK(save({"device edit"}, &snapshot) == Result::Conflict);
  CHECK(Storage.readFile(kPath) == "from web\noriginal\n");
  Storage.failNextReads(1);
  CHECK(network::handleNotesEntryRequest(true, "new").statusCode == 500);
  CHECK(Storage.readFile(kPath) == "from web\noriginal\n");
  const std::string oversized(kMaxFileBytes + 1, 'x');
  Storage.writeFile(kPath, oversized.c_str());
  CHECK(network::handleNotesGetRequest(true).statusCode == 500);
  CHECK(network::handleNotesEntryRequest(true, "new").statusCode == 500);
  CHECK(network::handleNotesSaveRequest(true, true, "{\"items\":[\"new\"]}").statusCode == 500);
  CHECK(Storage.readFile(kPath) == oversized.c_str());
}

TEST_CASE_FIXTURE(NotesFixture, "Quick notes failed writes and renames preserve original and permit retry") {
  using namespace QuickNotesStore;
  REQUIRE(save({"original"}) == Result::Ok);
  HalFile::failNextWrites(1);
  CHECK(save({"replacement"}) == Result::WriteError);
  CHECK(Storage.readFile(kPath) == "original\n");
  Storage.failNextRenames(1);
  CHECK(save({"replacement"}) == Result::WriteError);
  CHECK(Storage.readFile(kPath) == "original\n");
  REQUIRE(save({"replacement"}) == Result::Ok);
  CHECK(Storage.readFile(kPath) == "replacement\n");
}

TEST_CASE_FIXTURE(NotesFixture, "Quick notes recover interrupted replacement and allow empty collection") {
  using namespace QuickNotesStore;
  Storage.writeFile("/notes.txt.bak", "original\n");
  Storage.writeFile("/notes.txt.tmp", "replacement\n");
  Notes notes;
  REQUIRE(load(notes) == Result::Ok);
  CHECK(notes == Notes{"original"});
  REQUIRE(save({}) == Result::Ok);
  REQUIRE(load(notes) == Result::Ok);
  CHECK(notes.empty());
}

TEST_CASE_FIXTURE(NotesFixture, "Quick notes reject overlong API input instead of truncating UTF8") {
  using namespace QuickNotesStore;
  REQUIRE(save({"original"}) == Result::Ok);
  std::string text(119, 'a');
  text += "é";
  CHECK(network::handleNotesEntryRequest(true, text.c_str()).statusCode == 400);
  CHECK(Storage.readFile(kPath) == "original\n");
}

TEST_CASE_FIXTURE(NotesFixture, "Quick notes reject excess and malformed collections without discarding notes") {
  using namespace QuickNotesStore;
  REQUIRE(save({"original"}) == Result::Ok);
  CHECK(network::handleNotesSaveRequest(true, true, "{\"items\":[{}]}").statusCode == 400);
  CHECK(Storage.readFile(kPath) == "original\n");
  std::string json = "{\"items\":[";
  for (size_t i = 0; i <= kMaxNotes; ++i) {
    if (i) json += ',';
    json += "\"note\"";
  }
  json += "]}";
  CHECK(network::handleNotesSaveRequest(true, true, json.c_str()).statusCode == 409);
  CHECK(Storage.readFile(kPath) == "original\n");
  std::string excess;
  for (size_t i = 0; i <= kMaxNotes; ++i) excess += "note\n";
  Storage.writeFile(kPath, excess.c_str());
  Notes notes{"previous snapshot"};
  CHECK(load(notes) == Result::ReadError);
  CHECK(notes == Notes{"previous snapshot"});
  CHECK(prepend("new") == Result::ReadError);
  CHECK(Storage.readFile(kPath) == excess.c_str());
}
