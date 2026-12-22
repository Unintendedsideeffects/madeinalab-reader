#include <Arduino.h>
#include <ArduinoJson.h>
#include <HalStorage.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "doctest/doctest.h"
#include "features/stardict_dictionary/DictionaryStore.h"
#include "features/stardict_dictionary/Registration.h"

namespace {

struct StarDictFixtureGuard {
  StarDictFixtureGuard() { resetAll(); }
  ~StarDictFixtureGuard() { resetAll(); }

  static void resetAll() {
    Storage.reset();
    ESP.reset();
    DICTIONARIES.reset();
  }
};

void appendBE32(std::vector<uint8_t>& buf, uint32_t value) {
  buf.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
  buf.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
  buf.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
  buf.push_back(static_cast<uint8_t>(value & 0xFF));
}

void writeBytes(const std::string& path, const std::vector<uint8_t>& bytes) {
  HalFile file;
  REQUIRE(Storage.openFileForWrite("TEST", path, file));
  if (!bytes.empty()) {
    REQUIRE(file.write(bytes.data(), bytes.size()) == bytes.size());
  }
  file.flush();
  file.close();
}

void writeText(const std::string& path, const std::string& text) {
  std::vector<uint8_t> bytes(text.begin(), text.end());
  writeBytes(path, bytes);
}

int starDictCompare(const std::string& lhs, const std::string& rhs) {
  const unsigned char* a = reinterpret_cast<const unsigned char*>(lhs.c_str());
  const unsigned char* b = reinterpret_cast<const unsigned char*>(rhs.c_str());
  while (*a && *b) {
    const int ca = (*a < 0x80) ? std::tolower(*a) : *a;
    const int cb = (*b < 0x80) ? std::tolower(*b) : *b;
    if (ca != cb) return ca - cb;
    ++a;
    ++b;
  }
  const int ca = (*a < 0x80) ? std::tolower(*a) : *a;
  const int cb = (*b < 0x80) ? std::tolower(*b) : *b;
  return ca - cb;
}

bool isValidUtf8String(const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
      ++i;
      continue;
    }
    uint32_t cp = 0;
    size_t needed = 0;
    if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      needed = 2;
      if (cp == 0) return false;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      needed = 3;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      needed = 4;
    } else {
      return false;
    }
    if (i + needed > s.size()) return false;
    for (size_t j = 1; j < needed; ++j) {
      const unsigned char cc = static_cast<unsigned char>(s[i + j]);
      if ((cc & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (cc & 0x3F);
    }
    if ((needed == 2 && cp < 0x80) || (needed == 3 && cp < 0x800) || (needed == 4 && cp < 0x10000) ||
        (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) {
      return false;
    }
    i += needed;
  }
  return true;
}

struct DictWordSpec {
  std::string headword;
  std::string definition;
};

struct DictSynSpec {
  std::string synonym;
  uint32_t ordinal;
};

struct WrittenDictPaths {
  std::string ifoPath;
  std::string idxPath;
  std::string dictPath;
  std::string synPath;
  std::string synCachePath;
};

WrittenDictPaths writeStarDictFixture(const std::string& langDir, const std::string& stem, const std::string& bookname,
                                      const std::string& lang, const std::string& sameTypeSequence,
                                      std::vector<DictWordSpec> words, std::vector<DictSynSpec> synonyms = {},
                                      bool writeDictFile = true, bool writeDzInstead = false) {
  std::sort(words.begin(), words.end(),
            [](const DictWordSpec& a, const DictWordSpec& b) { return starDictCompare(a.headword, b.headword) < 0; });

  std::vector<uint8_t> dictBytes;
  std::vector<uint8_t> idxBytes;
  for (const auto& w : words) {
    const uint32_t offset = static_cast<uint32_t>(dictBytes.size());
    const uint32_t size = static_cast<uint32_t>(w.definition.size());
    dictBytes.insert(dictBytes.end(), w.definition.begin(), w.definition.end());
    idxBytes.insert(idxBytes.end(), w.headword.begin(), w.headword.end());
    idxBytes.push_back(0);
    appendBE32(idxBytes, offset);
    appendBE32(idxBytes, size);
  }

  std::vector<uint8_t> synBytes;
  if (!synonyms.empty()) {
    std::sort(synonyms.begin(), synonyms.end(),
              [](const DictSynSpec& a, const DictSynSpec& b) { return starDictCompare(a.synonym, b.synonym) < 0; });
    for (const auto& s : synonyms) {
      synBytes.insert(synBytes.end(), s.synonym.begin(), s.synonym.end());
      synBytes.push_back(0);
      appendBE32(synBytes, s.ordinal);
    }
  }

  const std::string base = "/dictionaries/" + langDir + "/" + stem;
  WrittenDictPaths paths;
  paths.ifoPath = base + ".ifo";
  paths.idxPath = base + ".idx";
  paths.dictPath = base + ".dict";
  paths.synPath = base + ".syn";
  paths.synCachePath = base + ".cprsyn";

  std::string ifo = "StarDict's dict ifo file\nversion=2.4.2\n";
  ifo += "bookname=" + bookname + "\n";
  ifo += "lang=" + lang + "\n";
  ifo += "wordcount=" + std::to_string(words.size()) + "\n";
  ifo += "idxfilesize=" + std::to_string(idxBytes.size()) + "\n";
  if (!synonyms.empty()) {
    ifo += "synwordcount=" + std::to_string(synonyms.size()) + "\n";
  }
  if (!sameTypeSequence.empty()) {
    ifo += "sametypesequence=" + sameTypeSequence + "\n";
  }

  writeText(paths.ifoPath, ifo);
  writeBytes(paths.idxPath, idxBytes);
  if (writeDzInstead) {
    writeBytes(paths.dictPath + ".dz", dictBytes);
  } else if (writeDictFile) {
    writeBytes(paths.dictPath, dictBytes);
  }
  if (!synonyms.empty()) {
    writeBytes(paths.synPath, synBytes);
  }
  return paths;
}

}  // namespace

TEST_CASE("StarDict registration compiles in and looks up words") {
  StarDictFixtureGuard guard;
  writeStarDictFixture("en", "basic", "Basic English", "en", "m",
                       {
                           {"apple", "A crisp orchard fruit."},
                           {"banana", "A curved yellow fruit."},
                       });

  REQUIRE(features::stardict_dictionary::hasAvailableDictionary());

  std::string outDef;
  REQUIRE(features::stardict_dictionary::lookupWord("apple", outDef));
  CHECK(outDef.find("apple") != std::string::npos);
  CHECK(outDef.find("Basic English") != std::string::npos);
  CHECK(outDef.find("A crisp orchard fruit.") != std::string::npos);
}

TEST_CASE("StarDict .syn lookup finds all 2100 synonyms and validates checkpoint cache") {
  StarDictFixtureGuard guard;

  constexpr int kHeadwordCount = 20;
  constexpr int kAliasCount = 2100;
  constexpr int kWordSynCount = 100;

  std::vector<DictWordSpec> words;
  words.reserve(kHeadwordCount);
  for (int i = 0; i < kHeadwordCount; ++i) {
    char hw[32];
    std::snprintf(hw, sizeof(hw), "head%02d", i);
    words.push_back({hw, std::string("Definition for ") + hw + "."});
  }

  std::vector<DictSynSpec> synonyms;
  synonyms.reserve(kAliasCount + kWordSynCount);
  for (int i = 0; i < kAliasCount; ++i) {
    char syn[32];
    std::snprintf(syn, sizeof(syn), "alias%04d", i);
    synonyms.push_back({syn, static_cast<uint32_t>(i % kHeadwordCount)});
  }
  for (int i = 0; i < kWordSynCount; ++i) {
    char syn[32];
    std::snprintf(syn, sizeof(syn), "word%04d", i);
    synonyms.push_back({syn, static_cast<uint32_t>(i % kHeadwordCount)});
  }

  const auto paths = writeStarDictFixture("en", "bigsyn", "Big Synonyms", "en", "m", words, synonyms);

  DICTIONARIES.scan();
  REQUIRE(DICTIONARIES.hasActiveDictionary());
  REQUIRE(DICTIONARIES.prepareActive());

  // Every single one of the 2,200 synonyms must resolve to its canonical headword.
  for (int i = 0; i < kAliasCount; ++i) {
    char syn[32];
    char expectedHw[32];
    std::snprintf(syn, sizeof(syn), "alias%04d", i);
    std::snprintf(expectedHw, sizeof(expectedHw), "head%02d", i % kHeadwordCount);

    const auto res = DICTIONARIES.lookup(syn, false);
    REQUIRE_MESSAGE(res.status == DictionaryLookupResult::Status::Found, "Failed to find synonym: ", syn);
    CHECK(res.headword == expectedHw);
  }
  for (int i = 0; i < kWordSynCount; ++i) {
    char syn[32];
    char expectedHw[32];
    std::snprintf(syn, sizeof(syn), "word%04d", i);
    std::snprintf(expectedHw, sizeof(expectedHw), "head%02d", i % kHeadwordCount);

    const auto res = DICTIONARIES.lookup(syn, false);
    REQUIRE_MESSAGE(res.status == DictionaryLookupResult::Status::Found, "Failed to find synonym: ", syn);
    CHECK(res.headword == expectedHw);
  }

  // Sparse checkpoint cache for .syn must have been written and survive reload.
  REQUIRE(Storage.exists(paths.synCachePath.c_str()));

  SUBCASE("corrupt or mismatched .cprsyn cache is rejected and rebuilt") {
    // Bad magic
    writeBytes(paths.synCachePath,
               {0x00, 0x00, 0x00, 0x00, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0});
    DICTIONARIES.reset();
    const auto r1 = DICTIONARIES.lookup("alias1337", false);
    REQUIRE(r1.status == DictionaryLookupResult::Status::Found);
    CHECK(r1.headword == "head17");

    // Truncated cache file
    writeBytes(paths.synCachePath, {0x44, 0x53, 0x59, 0x4E, 0, 0, 0, 1});
    DICTIONARIES.reset();
    const auto r2 = DICTIONARIES.lookup("alias2099", false);
    REQUIRE(r2.status == DictionaryLookupResult::Status::Found);
    CHECK(r2.headword == "head19");

    // Wrong version in header
    std::vector<uint8_t> badVersion;
    appendBE32(badVersion, 0x4453594E);  // DSYN
    appendBE32(badVersion, 99);          // bad version
    appendBE32(badVersion, 12345);
    appendBE32(badVersion, 1);
    appendBE32(badVersion, 1);
    appendBE32(badVersion, 0);
    writeBytes(paths.synCachePath, badVersion);
    DICTIONARIES.reset();
    const auto r3 = DICTIONARIES.lookup("alias0000", false);
    REQUIRE(r3.status == DictionaryLookupResult::Status::Found);
    CHECK(r3.headword == "head00");
  }

  SUBCASE("linear fallback finds synonyms when checkpoint cache cannot be built") {
    Storage.remove(paths.synCachePath.c_str());
    DICTIONARIES.reset();
    DICTIONARIES.scan();
    REQUIRE(DICTIONARIES.prepareActive());

    // Simulate tight heap below the .syn checkpoint guard so checkpoint build refuses to allocate,
    // while still leaving enough headroom to read a short definition.
    ESP.overrideFreeHeap = 24 * 1024;
    ESP.overrideMaxAllocHeap = 24 * 1024;

    const auto res = DICTIONARIES.lookup("alias1999", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "head19");
    CHECK_FALSE(Storage.exists(paths.synCachePath.c_str()));
  }
}

TEST_CASE("StarDict truncated UTF-8 definitions preserve UTF-8 while genuine Windows-1252 still decodes") {
  StarDictFixtureGuard guard;

  // Build definitions that cross the 8192-byte read cap mid-UTF-8 character.
  const std::string utf8Header = "Übung café naïve — ";
  auto makeTruncatedAt = [&](const std::string& trailingChar, size_t prefixBytesToKeepOfChar) {
    // We want byte index 8192 to split trailingChar after prefixBytesToKeepOfChar bytes.
    const size_t targetStart = 8192 - prefixBytesToKeepOfChar;
    std::string def = utf8Header;
    REQUIRE(def.size() < targetStart);
    def.append(targetStart - def.size(), 'a');
    def += trailingChar;
    def += " trailing suffix";
    return def;
  };

  // 2-byte UTF-8: 'é' = \xC3\xA9, split after 1 byte
  const std::string trunc2Byte = makeTruncatedAt("\xC3\xA9", 1);
  // 3-byte UTF-8: '日' = \xE6\x97\xA5, split after 1 byte and after 2 bytes
  const std::string trunc3Byte1 = makeTruncatedAt("\xE6\x97\xA5", 1);
  const std::string trunc3Byte2 = makeTruncatedAt("\xE6\x97\xA5", 2);
  // 4-byte UTF-8: U+1F600 = \xF0\x9F\x98\x80, split after 3 bytes
  const std::string trunc4Byte3 = makeTruncatedAt("\xF0\x9F\x98\x80", 3);

  // Genuine Windows-1252 (non-truncated), ending with 0xE9 ('é') which resembles a 3-byte UTF-8 lead byte.
  const std::string win1252Short = "caf\xE9 \x80 \x93 \xFC";
  // Genuine Windows-1252 (truncated > 8192 bytes) with Windows-1252 bytes earlier and at the boundary.
  std::string win1252Long = "caf\xE9 ";
  win1252Long.append(8191 - win1252Long.size(), 'b');
  win1252Long.push_back(static_cast<char>(0xE9));
  win1252Long += " more";

  writeStarDictFixture("en", "encoding", "Encoding Test", "en", "m",
                       {
                           {"trunc2", trunc2Byte},
                           {"trunc3a", trunc3Byte1},
                           {"trunc3b", trunc3Byte2},
                           {"trunc4", trunc4Byte3},
                           {"winlong", win1252Long},
                           {"winshort", win1252Short},
                       });

  DICTIONARIES.scan();
  REQUIRE(DICTIONARIES.hasActiveDictionary());

  for (const char* key : {"trunc2", "trunc3a", "trunc3b", "trunc4"}) {
    const auto res = DICTIONARIES.lookup(key, false);
    REQUIRE_MESSAGE(res.status == DictionaryLookupResult::Status::Found, "key=", key);
    CHECK(res.truncated);
    CHECK(isValidUtf8String(res.definition));
    CHECK_MESSAGE(res.definition.find("Übung café naïve") != std::string::npos, "Garbled UTF-8 for key=", key,
                  " got prefix=", res.definition.substr(0, 48));
  }

  {
    const auto res = DICTIONARIES.lookup("winshort", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK_FALSE(res.truncated);
    CHECK(isValidUtf8String(res.definition));
    // 0xE9 -> é, 0x80 -> €, 0x93 -> “, 0xFC -> ü
    CHECK(res.definition.find("café") != std::string::npos);
    CHECK(res.definition.find("€") != std::string::npos);
    CHECK(res.definition.find("ü") != std::string::npos);
  }

  {
    const auto res = DICTIONARIES.lookup("winlong", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.truncated);
    CHECK(isValidUtf8String(res.definition));
    CHECK(res.definition.find("café") != std::string::npos);
  }
}

TEST_CASE("StarDict picks first usable dictionary and recovers when active dictionary files disappear") {
  StarDictFixtureGuard guard;

  // Sorted order by languageId: "a_comp" (compressed), "b_broken" (missing .dict), "c_good" (usable), "d_backup"
  // (usable)
  writeStarDictFixture("a_comp", "comp", "Compressed Dict", "en", "m", {{"alpha", "first"}}, {}, true, true);
  writeStarDictFixture("b_broken", "broken", "Incomplete Dict", "en", "m", {{"beta", "second"}}, {}, false, false);
  const auto goodPaths =
      writeStarDictFixture("c_good", "good", "Good Dict", "en", "m", {{"gamma", "third"}}, {}, true, false);
  const auto backupPaths =
      writeStarDictFixture("d_backup", "backup", "Backup Dict", "en", "m", {{"delta", "fourth"}}, {}, true, false);

  SUBCASE("skips compressed and incomplete dictionaries at index 0 and 1") {
    std::string outDef;
    REQUIRE(features::stardict_dictionary::hasAvailableDictionary());
    REQUIRE(features::stardict_dictionary::lookupWord("gamma", outDef));
    CHECK(outDef.find("Good Dict") != std::string::npos);
    CHECK(outDef.find("third") != std::string::npos);
  }

  SUBCASE("deleted active dictionary clears activeIfoPath and selects next usable dictionary") {
    DICTIONARIES.scan();
    REQUIRE(DICTIONARIES.hasActiveDictionary());
    auto r1 = DICTIONARIES.lookup("gamma", false);
    REQUIRE(r1.status == DictionaryLookupResult::Status::Found);
    CHECK(r1.dictionaryName == "Good Dict");

    // Delete the active dictionary's .dict file while .ifo remains, simulating partial deletion.
    REQUIRE(Storage.remove(goodPaths.dictPath.c_str()));

    // Hot path: store detects files are gone, clears activeIfoPath, switches to Backup Dict.
    auto r2 = DICTIONARIES.lookup("delta", false);
    REQUIRE(r2.status == DictionaryLookupResult::Status::Found);
    CHECK(r2.dictionaryName == "Backup Dict");
    CHECK(r2.definition == "fourth");

    // Cold boot path: config points to a completely deleted dictionary.
    REQUIRE(Storage.remove(goodPaths.ifoPath.c_str()));
    REQUIRE(Storage.remove(goodPaths.idxPath.c_str()));
    writeText("/.crosspoint/dictionary_config.json",
              std::string("{\"activeIfoPath\":\"") + goodPaths.ifoPath +
                  "\",\"definitionTextSize\":0,\"definitionTextSizeVersion\":4}");
    DICTIONARIES.reset();

    REQUIRE(DICTIONARIES.hasActiveDictionary());
    auto r3 = DICTIONARIES.lookup("delta", false);
    REQUIRE(r3.status == DictionaryLookupResult::Status::Found);
    CHECK(r3.dictionaryName == "Backup Dict");

    // Now delete the last usable dictionary too: activeIfoPath must be cleared and no dictionary active.
    REQUIRE(Storage.remove(backupPaths.dictPath.c_str()));
    DICTIONARIES.reset();
    CHECK_FALSE(DICTIONARIES.hasActiveDictionary());
    CHECK_FALSE(features::stardict_dictionary::hasAvailableDictionary());

    const String savedConfig = Storage.readFile("/.crosspoint/dictionary_config.json");
    JsonDocument doc;
    REQUIRE(deserializeJson(doc, savedConfig.c_str()) == DeserializationError::Ok);
    CHECK(std::string(doc["activeIfoPath"] | "unset") == "");
  }
}

TEST_CASE("StarDict looks up trimmed original spelling before lowercase and fallbacks") {
  StarDictFixtureGuard guard;

  writeStarDictFixture("de", "german", "German Dict", "de", "m",
                       {
                           {"apple", "A fruit."},
                           {"walk", "To move on foot."},
                           {"Übung", "Practice or exercise."},
                           {"übel", "Bad or ill."},
                       },
                       {
                           {"Übungen", 2},  // ordinal of "Übung" after sorting: apple(0), walk(1), Übung(2), übel(3)
                       });

  DICTIONARIES.scan();
  REQUIRE(DICTIONARIES.hasActiveDictionary());

  // Original non-ASCII uppercase spelling must match directly.
  {
    const auto res = DICTIONARIES.lookup("Übung", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "Übung");
    CHECK(res.definition == "Practice or exercise.");
  }

  // Trimmed original spelling with surrounding punctuation and soft hyphen.
  {
    const auto res = DICTIONARIES.lookup(
        "«Ü\xC2\xAD"
        "bung»,",
        false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "Übung");
  }

  // Synonym with non-ASCII uppercase spelling.
  {
    const auto res = DICTIONARIES.lookup("Übungen", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "Übung");
  }

  // Capitalized non-ASCII query matching lowercase non-ASCII headword.
  {
    const auto res = DICTIONARIES.lookup("Übel", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "übel");
    CHECK(res.definition == "Bad or ill.");
  }

  // ASCII uppercase query matching lowercase headword.
  {
    const auto res = DICTIONARIES.lookup("APPLE", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "apple");
  }

  // Existing English/plural fallback still works.
  {
    const auto res = DICTIONARIES.lookup("Apples", false);
    REQUIRE(res.status == DictionaryLookupResult::Status::Found);
    CHECK(res.headword == "apple");
  }
}
