#pragma once

#include <cstddef>
#include <cstdint>

#include "StreamingJsonParser.h"

enum class ReleaseVariant : uint8_t {
  Standard = 0,
  Full = 1,
  Lean = 2,
};

struct ReleaseAssetEntry {
  static constexpr size_t TAG_BUF_SIZE = 32;
  static constexpr size_t RELEASE_NAME_BUF_SIZE = 40;
  static constexpr size_t ASSET_NAME_BUF_SIZE = 48;
  static constexpr size_t URL_BUF_SIZE = 160;
  static constexpr size_t DIGEST_BUF_SIZE = 72;
  static constexpr size_t UPDATED_AT_BUF_SIZE = 24;

  char tagName[TAG_BUF_SIZE];
  char releaseName[RELEASE_NAME_BUF_SIZE];
  char assetName[ASSET_NAME_BUF_SIZE];
  char downloadUrl[URL_BUF_SIZE];
  char digest[DIGEST_BUF_SIZE];
  char updatedAt[UPDATED_AT_BUF_SIZE];
  size_t size;
  ReleaseVariant variant;
  bool prerelease;

  const char* version() const { return releaseName[0] != '\0' ? releaseName : tagName; }
};

class ReleaseListParser {
 public:
  static constexpr size_t MAX_ENTRIES = 16;

  ReleaseListParser();

  ReleaseListParser(const ReleaseListParser&) = delete;
  ReleaseListParser& operator=(const ReleaseListParser&) = delete;

  void reset();
  void feed(const char* data, size_t len);

  bool hasError() const;
  bool isComplete() const;
  bool isTruncated() const;
  size_t getEntryCount() const;
  const ReleaseAssetEntry& getEntry(size_t index) const;
  const ReleaseAssetEntry* getEntries() const;

 private:
  enum class Position : uint8_t {
    BEFORE_ROOT,
    IN_ROOT_ARRAY,
    IN_RELEASE_OBJECT,
    IN_ASSETS_ARRAY,
    IN_ASSET_OBJECT,
    DONE,
    INVALID,
  };

  enum class LastKey : uint8_t {
    NONE,
    TAG_NAME,
    RELEASE_NAME,
    PRERELEASE,
    DRAFT,
    ASSETS,
    ASSET_NAME,
    ASSET_SIZE,
    ASSET_DIGEST,
    ASSET_URL,
    ASSET_UPDATED_AT,
  };

  static void sOnKey(void* ctx, const char* key, size_t len);
  static void sOnString(void* ctx, const char* value, size_t len);
  static void sOnNumber(void* ctx, const char* value, size_t len);
  static void sOnBool(void* ctx, bool value);
  static void sOnNull(void* ctx);
  static void sOnObjectStart(void* ctx);
  static void sOnObjectEnd(void* ctx);
  static void sOnArrayStart(void* ctx);
  static void sOnArrayEnd(void* ctx);

  void resetCurrentRelease();
  void resetCurrentAsset();
  void noteDroppedValueIfPending();
  void commitAsset();
  void commitRelease();

  StreamingJsonParser parser;

  Position position;
  LastKey lastKey;
  uint8_t releaseDepth;
  uint8_t assetDepth;
  uint8_t assetsArrayExtraDepth;
  bool rootError;
  bool truncated;

  ReleaseAssetEntry entries[MAX_ENTRIES];
  size_t entryCount;

  // Per-release scratch state
  size_t releaseFirstEntryIndex;
  char currentReleaseTag[ReleaseAssetEntry::TAG_BUF_SIZE];
  char currentReleaseName[ReleaseAssetEntry::RELEASE_NAME_BUF_SIZE];
  bool currentReleasePrerelease;
  bool currentReleaseDraft;
  bool currentReleaseInvalid;
  bool releaseHitCap;

  // Per-asset scratch state
  char currentAssetName[ReleaseAssetEntry::ASSET_NAME_BUF_SIZE];
  char currentAssetUrl[ReleaseAssetEntry::URL_BUF_SIZE];
  char currentAssetDigest[ReleaseAssetEntry::DIGEST_BUF_SIZE];
  char currentAssetUpdatedAt[ReleaseAssetEntry::UPDATED_AT_BUF_SIZE];
  size_t currentAssetSize;
  bool currentAssetInvalid;
};

static_assert(sizeof(ReleaseListParser) <= 7680);
