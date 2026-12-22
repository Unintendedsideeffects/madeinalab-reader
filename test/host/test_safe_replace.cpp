#include <HalStorage.h>

#include <string>

#include "doctest/doctest.h"
#include "util/SafeReplace.h"

namespace {

struct StorageResetGuard {
  StorageResetGuard() { Storage.reset(); }
  ~StorageResetGuard() { Storage.reset(); }
};

struct FailSelectedRenames {
  int renameCalls = 0;
  bool failSecond = false;
  bool failThird = false;
};

safe_replace::FsOps makeFaultInjectedOps(FailSelectedRenames& state) {
  return safe_replace::FsOps{
      &state,
      [](void*, const char* path) { return Storage.exists(path); },
      [](void*, const char* path) { return Storage.remove(path); },
      [](void* ctx, const char* oldPath, const char* newPath) {
        auto* s = static_cast<FailSelectedRenames*>(ctx);
        ++s->renameCalls;
        if ((s->renameCalls == 2 && s->failSecond) || (s->renameCalls == 3 && s->failThird)) {
          return false;
        }
        return Storage.rename(oldPath, newPath);
      },
  };
}

}  // namespace

TEST_CASE("safe_replace path helpers build hidden sibling names and enforce 255-byte limit") {
  CHECK(safe_replace::stagingPath("/book.epub") == "/.book.epub.upload-part");
  CHECK(safe_replace::backupPath("/book.epub") == "/.book.epub.upload-bak");
  CHECK(safe_replace::stagingPath("/books/scifi/dune.epub") == "/books/scifi/.dune.epub.upload-part");
  CHECK(safe_replace::backupPath("/books/scifi/dune.epub") == "/books/scifi/.dune.epub.upload-bak");
  CHECK(safe_replace::stagingPath("book.epub") == ".book.epub.upload-part");
  CHECK(safe_replace::backupPath("book.epub") == ".book.epub.upload-bak");

  CHECK(safe_replace::stagingPath(nullptr).empty());
  CHECK(safe_replace::backupPath(nullptr).empty());
  CHECK(safe_replace::stagingPath("").empty());
  CHECK(safe_replace::stagingPath("/").empty());
  CHECK(safe_replace::stagingPath("/books/").empty());
  CHECK(safe_replace::stagingPath("/books/.").empty());
  CHECK(safe_replace::stagingPath("/books/..").empty());

  // 1 ('.') + 242 + 12 (".upload-part") == 255 bytes: accepted for both.
  const std::string maxStagingName(242, 'a');
  CHECK_FALSE(safe_replace::stagingPath("/dir/" + maxStagingName).empty());
  CHECK_FALSE(safe_replace::backupPath("/dir/" + maxStagingName).empty());

  // 1 ('.') + 243 + 12 (".upload-part") == 256 bytes: staging rejected.
  const std::string overStagingName(243, 'a');
  CHECK(safe_replace::stagingPath("/dir/" + overStagingName).empty());
  CHECK_FALSE(safe_replace::backupPath("/dir/" + overStagingName).empty());

  // 1 ('.') + 244 + 11 (".upload-bak") == 256 bytes: both rejected.
  const std::string overBothName(244, 'a');
  CHECK(safe_replace::stagingPath("/dir/" + overBothName).empty());
  CHECK(safe_replace::backupPath("/dir/" + overBothName).empty());

  StorageResetGuard reset;
  CHECK_FALSE(safe_replace::commit("/dir/" + overStagingName));
  CHECK_FALSE(safe_replace::recover("/dir/" + overStagingName));
}

TEST_CASE("safe_replace commits a new file") {
  StorageResetGuard reset;
  const std::string target = "/books/new.epub";
  const std::string staging = safe_replace::stagingPath(target);
  const std::string backup = safe_replace::backupPath(target);

  REQUIRE(Storage.writeFile(staging.c_str(), "new-book-data"));
  REQUIRE(safe_replace::commit(target));

  CHECK(Storage.exists(target.c_str()));
  CHECK(Storage.readFile(target.c_str()) == "new-book-data");
  CHECK_FALSE(Storage.exists(staging.c_str()));
  CHECK_FALSE(Storage.exists(backup.c_str()));
}

TEST_CASE("safe_replace replaces an existing file atomically") {
  StorageResetGuard reset;
  const std::string target = "/books/existing.epub";
  const std::string staging = safe_replace::stagingPath(target);
  const std::string backup = safe_replace::backupPath(target);

  REQUIRE(Storage.writeFile(target.c_str(), "old-book-data"));
  REQUIRE(Storage.writeFile(staging.c_str(), "new-book-data"));

  REQUIRE(safe_replace::commit(target));

  CHECK(Storage.exists(target.c_str()));
  CHECK(Storage.readFile(target.c_str()) == "new-book-data");
  CHECK_FALSE(Storage.exists(staging.c_str()));
  CHECK_FALSE(Storage.exists(backup.c_str()));
}

TEST_CASE("safe_replace preserves original file when first rename fails") {
  StorageResetGuard reset;
  const std::string target = "/books/keep.epub";
  const std::string staging = safe_replace::stagingPath(target);
  const std::string backup = safe_replace::backupPath(target);

  REQUIRE(Storage.writeFile(target.c_str(), "original-data"));
  REQUIRE(Storage.writeFile(staging.c_str(), "replacement-data"));

  Storage.failNextRenames(1);
  CHECK_FALSE(safe_replace::commit(target));

  CHECK(Storage.exists(target.c_str()));
  CHECK(Storage.readFile(target.c_str()) == "original-data");
  CHECK_FALSE(Storage.exists(backup.c_str()));
  CHECK_FALSE(Storage.exists(staging.c_str()));
}

TEST_CASE("safe_replace rolls back cleanly when second rename fails") {
  StorageResetGuard reset;
  const std::string target = "/books/rollback.epub";
  const std::string staging = safe_replace::stagingPath(target);
  const std::string backup = safe_replace::backupPath(target);

  REQUIRE(Storage.writeFile(target.c_str(), "original-data"));
  REQUIRE(Storage.writeFile(staging.c_str(), "replacement-data"));

  FailSelectedRenames fault{0, /*failSecond=*/true, /*failThird=*/false};
  const safe_replace::FsOps ops = makeFaultInjectedOps(fault);

  CHECK_FALSE(safe_replace::commit(target.c_str(), ops));

  CHECK(fault.renameCalls == 3);
  CHECK(Storage.exists(target.c_str()));
  CHECK(Storage.readFile(target.c_str()) == "original-data");
  CHECK_FALSE(Storage.exists(backup.c_str()));
  CHECK_FALSE(Storage.exists(staging.c_str()));
}

TEST_CASE("safe_replace keeps backup when rollback also fails and recovers later") {
  StorageResetGuard reset;
  const std::string target = "/books/double-fail.epub";
  const std::string staging = safe_replace::stagingPath(target);
  const std::string backup = safe_replace::backupPath(target);

  REQUIRE(Storage.writeFile(target.c_str(), "original-data"));
  REQUIRE(Storage.writeFile(staging.c_str(), "replacement-data"));

  FailSelectedRenames fault{0, /*failSecond=*/true, /*failThird=*/true};
  const safe_replace::FsOps ops = makeFaultInjectedOps(fault);

  CHECK_FALSE(safe_replace::commit(target.c_str(), ops));

  CHECK(fault.renameCalls == 3);
  CHECK_FALSE(Storage.exists(target.c_str()));
  CHECK_FALSE(Storage.exists(staging.c_str()));
  REQUIRE(Storage.exists(backup.c_str()));
  CHECK(Storage.readFile(backup.c_str()) == "original-data");

  // Once the storage fault clears, recover() restores the surviving backup.
  REQUIRE(safe_replace::recover(target));
  CHECK(Storage.exists(target.c_str()));
  CHECK(Storage.readFile(target.c_str()) == "original-data");
  CHECK_FALSE(Storage.exists(backup.c_str()));
  CHECK_FALSE(Storage.exists(staging.c_str()));
}

TEST_CASE("safe_replace::recover handles power loss at every step") {
  StorageResetGuard reset;
  const std::string target = "/books/power.epub";
  const std::string staging = safe_replace::stagingPath(target);
  const std::string backup = safe_replace::backupPath(target);

  SUBCASE("power loss while staging a brand-new file") {
    REQUIRE(Storage.writeFile(staging.c_str(), "partial-new"));
    REQUIRE(safe_replace::recover(target));
    CHECK_FALSE(Storage.exists(target.c_str()));
    CHECK_FALSE(Storage.exists(staging.c_str()));
    CHECK_FALSE(Storage.exists(backup.c_str()));
  }

  SUBCASE("power loss while staging a replacement") {
    REQUIRE(Storage.writeFile(target.c_str(), "good-old"));
    REQUIRE(Storage.writeFile(staging.c_str(), "partial-new"));
    REQUIRE(safe_replace::recover(target));
    CHECK(Storage.readFile(target.c_str()) == "good-old");
    CHECK_FALSE(Storage.exists(staging.c_str()));
    CHECK_FALSE(Storage.exists(backup.c_str()));
  }

  SUBCASE("power loss after moving target to backup but before moving staging to target") {
    REQUIRE(Storage.writeFile(backup.c_str(), "good-old"));
    REQUIRE(Storage.writeFile(staging.c_str(), "staged-new"));
    REQUIRE(safe_replace::recover(target));
    CHECK(Storage.exists(target.c_str()));
    CHECK(Storage.readFile(target.c_str()) == "good-old");
    CHECK_FALSE(Storage.exists(backup.c_str()));
    CHECK_FALSE(Storage.exists(staging.c_str()));
  }

  SUBCASE("power loss after moving staging to target but before removing backup") {
    REQUIRE(Storage.writeFile(target.c_str(), "committed-new"));
    REQUIRE(Storage.writeFile(backup.c_str(), "old-backup"));
    REQUIRE(safe_replace::recover(target));
    CHECK(Storage.readFile(target.c_str()) == "committed-new");
    CHECK_FALSE(Storage.exists(backup.c_str()));
    CHECK_FALSE(Storage.exists(staging.c_str()));
  }

  SUBCASE("power loss with target, backup, and stale staging all present") {
    REQUIRE(Storage.writeFile(target.c_str(), "committed-new"));
    REQUIRE(Storage.writeFile(backup.c_str(), "old-backup"));
    REQUIRE(Storage.writeFile(staging.c_str(), "stale-part"));
    REQUIRE(safe_replace::recover(target));
    CHECK(Storage.readFile(target.c_str()) == "committed-new");
    CHECK_FALSE(Storage.exists(backup.c_str()));
    CHECK_FALSE(Storage.exists(staging.c_str()));
  }

  SUBCASE("recover never deletes backup if restoring backup fails") {
    REQUIRE(Storage.writeFile(backup.c_str(), "only-surviving-copy"));
    REQUIRE(Storage.writeFile(staging.c_str(), "partial-new"));
    Storage.failNextRenames(1);

    CHECK_FALSE(safe_replace::recover(target));
    CHECK_FALSE(Storage.exists(target.c_str()));
    CHECK(Storage.exists(backup.c_str()));
    CHECK(Storage.readFile(backup.c_str()) == "only-surviving-copy");
    CHECK_FALSE(Storage.exists(staging.c_str()));
  }
}

TEST_CASE("safe_replace never touches a user's own X.bak or X.part files") {
  StorageResetGuard reset;
  const std::string target = "/books/novel.epub";
  const std::string userBak = target + ".bak";
  const std::string userPart = target + ".part";
  const std::string staging = safe_replace::stagingPath(target);

  REQUIRE(Storage.writeFile(target.c_str(), "v1"));
  REQUIRE(Storage.writeFile(userBak.c_str(), "user-own-backup"));
  REQUIRE(Storage.writeFile(userPart.c_str(), "user-own-part"));

  // Recovery at start, successful replace, and aborted replace all leave user files intact.
  REQUIRE(safe_replace::recover(target));
  REQUIRE(Storage.writeFile(staging.c_str(), "v2"));
  REQUIRE(safe_replace::commit(target));

  CHECK(Storage.readFile(target.c_str()) == "v2");
  CHECK(Storage.readFile(userBak.c_str()) == "user-own-backup");
  CHECK(Storage.readFile(userPart.c_str()) == "user-own-part");

  // Simulate an aborted upload after staging some bytes.
  REQUIRE(Storage.writeFile(staging.c_str(), "aborted-v3"));
  REQUIRE(safe_replace::recover(target));

  CHECK(Storage.readFile(target.c_str()) == "v2");
  CHECK_FALSE(Storage.exists(staging.c_str()));
  CHECK(Storage.readFile(userBak.c_str()) == "user-own-backup");
  CHECK(Storage.readFile(userPart.c_str()) == "user-own-part");
}
