#include "ReleaseListParser.h"

#include <cstring>
#include <limits>

#include "ReleaseAssetName.h"

namespace {

bool copyExact(char* dst, size_t dstSize, const char* src, size_t srcLen) {
  if (srcLen >= dstSize) {
    dst[0] = '\0';
    return false;
  }
  memcpy(dst, src, srcLen);
  dst[srcLen] = '\0';
  return true;
}

bool classifyInstallableAsset(const char* name, ReleaseVariant& outVariant) {
  if (name == nullptr || name[0] == '\0') {
    return false;
  }
  if (release_asset::isVersionedFirmwareBin(name)) {
    outVariant = ReleaseVariant::Standard;
    return true;
  }
  if (strcmp(name, "crosspoint-full.bin") == 0) {
    outVariant = ReleaseVariant::Full;
    return true;
  }
  if (strcmp(name, "crosspoint-lean.bin") == 0) {
    outVariant = ReleaseVariant::Lean;
    return true;
  }
  return false;
}

bool isValidSha256Digest(const char* digest) {
  if (digest == nullptr) {
    return false;
  }
  constexpr char prefix[] = "sha256:";
  constexpr size_t prefixLen = 7;
  constexpr size_t hexLen = 64;
  if (strncmp(digest, prefix, prefixLen) != 0) {
    return false;
  }
  for (size_t i = 0; i < hexLen; ++i) {
    const char c = digest[prefixLen + i];
    const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    if (!isHex) {
      return false;
    }
  }
  return digest[prefixLen + hexLen] == '\0';
}

bool parseUnsignedSize(const char* value, size_t len, size_t& outSize) {
  if (value == nullptr || len == 0) {
    return false;
  }
  size_t acc = 0;
  constexpr size_t maxSize = std::numeric_limits<size_t>::max();
  for (size_t i = 0; i < len; ++i) {
    const char c = value[i];
    if (c < '0' || c > '9') {
      return false;
    }
    const size_t digit = static_cast<size_t>(c - '0');
    if (acc > (maxSize - digit) / 10) {
      return false;
    }
    acc = acc * 10 + digit;
  }
  outSize = acc;
  return true;
}

}  // namespace

ReleaseListParser::ReleaseListParser()
    : parser(JsonCallbacks{this, sOnKey, sOnString, sOnNumber, sOnBool, sOnNull, sOnObjectStart, sOnObjectEnd,
                           sOnArrayStart, sOnArrayEnd}) {
  reset();
}

void ReleaseListParser::reset() {
  parser.reset();
  position = Position::BEFORE_ROOT;
  lastKey = LastKey::NONE;
  releaseDepth = 0;
  assetDepth = 0;
  assetsArrayExtraDepth = 0;
  rootError = false;
  truncated = false;
  entryCount = 0;
  resetCurrentRelease();
  resetCurrentAsset();
}

void ReleaseListParser::resetCurrentRelease() {
  releaseFirstEntryIndex = entryCount;
  currentReleaseTag[0] = '\0';
  currentReleaseName[0] = '\0';
  currentReleasePrerelease = false;
  currentReleaseDraft = false;
  currentReleaseInvalid = false;
  releaseHitCap = false;
}

void ReleaseListParser::resetCurrentAsset() {
  currentAssetName[0] = '\0';
  currentAssetUrl[0] = '\0';
  currentAssetDigest[0] = '\0';
  currentAssetUpdatedAt[0] = '\0';
  currentAssetSize = 0;
  currentAssetInvalid = false;
}

void ReleaseListParser::feed(const char* data, size_t len) {
  if (data == nullptr || len == 0 || hasError()) {
    return;
  }
  parser.feed(data, len);
}

bool ReleaseListParser::hasError() const { return parser.hasError() || rootError; }
bool ReleaseListParser::isComplete() const { return !hasError() && position == Position::DONE; }
bool ReleaseListParser::isTruncated() const { return truncated; }
size_t ReleaseListParser::getEntryCount() const { return entryCount; }
const ReleaseAssetEntry& ReleaseListParser::getEntry(size_t index) const { return entries[index]; }
const ReleaseAssetEntry* ReleaseListParser::getEntries() const { return entries; }

void ReleaseListParser::noteDroppedValueIfPending() {
  // StreamingJsonParser silently drops tokens >= TOKEN_BUF_SIZE without firing
  // onString/onNumber. If lastKey is still pending when the next key or closing
  // brace arrives at the same depth, that field's value overflowed and must be
  // rejected rather than silently treated as absent or cut.
  switch (lastKey) {
    case LastKey::TAG_NAME:
    case LastKey::RELEASE_NAME:
      currentReleaseInvalid = true;
      break;
    case LastKey::ASSET_NAME:
    case LastKey::ASSET_SIZE:
    case LastKey::ASSET_DIGEST:
    case LastKey::ASSET_URL:
    case LastKey::ASSET_UPDATED_AT:
      currentAssetInvalid = true;
      break;
    default:
      break;
  }
  lastKey = LastKey::NONE;
}

void ReleaseListParser::commitAsset() {
  ReleaseVariant variant = ReleaseVariant::Standard;
  const bool valid = !currentAssetInvalid && classifyInstallableAsset(currentAssetName, variant) &&
                     currentAssetUrl[0] != '\0' && isValidSha256Digest(currentAssetDigest);

  if (valid) {
    if (entryCount < MAX_ENTRIES) {
      ReleaseAssetEntry& dst = entries[entryCount++];
      dst.tagName[0] = '\0';
      dst.releaseName[0] = '\0';
      memcpy(dst.assetName, currentAssetName, sizeof(dst.assetName));
      memcpy(dst.downloadUrl, currentAssetUrl, sizeof(dst.downloadUrl));
      memcpy(dst.digest, currentAssetDigest, sizeof(dst.digest));
      memcpy(dst.updatedAt, currentAssetUpdatedAt, sizeof(dst.updatedAt));
      dst.size = currentAssetSize;
      dst.variant = variant;
      dst.prerelease = false;
    } else {
      releaseHitCap = true;
    }
  }

  resetCurrentAsset();
}

void ReleaseListParser::commitRelease() {
  if (currentReleaseDraft || currentReleaseInvalid || currentReleaseTag[0] == '\0') {
    entryCount = releaseFirstEntryIndex;
  } else {
    for (size_t i = releaseFirstEntryIndex; i < entryCount; ++i) {
      memcpy(entries[i].tagName, currentReleaseTag, sizeof(entries[i].tagName));
      memcpy(entries[i].releaseName, currentReleaseName, sizeof(entries[i].releaseName));
      entries[i].prerelease = currentReleasePrerelease;
    }
    if (releaseHitCap) {
      truncated = true;
    }
  }
  resetCurrentRelease();
}

// -- SAX callbacks (static trampolines) -------------------------------------

void ReleaseListParser::sOnKey(void* ctx, const char* key, size_t len) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  switch (self->position) {
    case Position::IN_RELEASE_OBJECT:
      if (self->releaseDepth == 1) {
        self->noteDroppedValueIfPending();
        if (len == 8 && memcmp(key, "tag_name", 8) == 0) {
          self->lastKey = LastKey::TAG_NAME;
        } else if (len == 4 && memcmp(key, "name", 4) == 0) {
          self->lastKey = LastKey::RELEASE_NAME;
        } else if (len == 10 && memcmp(key, "prerelease", 10) == 0) {
          self->lastKey = LastKey::PRERELEASE;
        } else if (len == 5 && memcmp(key, "draft", 5) == 0) {
          self->lastKey = LastKey::DRAFT;
        } else if (len == 6 && memcmp(key, "assets", 6) == 0) {
          self->lastKey = LastKey::ASSETS;
        } else {
          self->lastKey = LastKey::NONE;
        }
      }
      break;
    case Position::IN_ASSET_OBJECT:
      if (self->assetDepth == 1) {
        self->noteDroppedValueIfPending();
        if (len == 4 && memcmp(key, "name", 4) == 0) {
          self->lastKey = LastKey::ASSET_NAME;
        } else if (len == 4 && memcmp(key, "size", 4) == 0) {
          self->lastKey = LastKey::ASSET_SIZE;
        } else if (len == 6 && memcmp(key, "digest", 6) == 0) {
          self->lastKey = LastKey::ASSET_DIGEST;
        } else if (len == 20 && memcmp(key, "browser_download_url", 20) == 0) {
          self->lastKey = LastKey::ASSET_URL;
        } else if (len == 10 && memcmp(key, "updated_at", 10) == 0) {
          self->lastKey = LastKey::ASSET_UPDATED_AT;
        } else {
          self->lastKey = LastKey::NONE;
        }
      }
      break;
    default:
      break;
  }
}

void ReleaseListParser::sOnString(void* ctx, const char* value, size_t len) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  if (self->position == Position::BEFORE_ROOT || self->position == Position::DONE) {
    self->rootError = true;
    self->position = Position::INVALID;
    return;
  }

  if (self->position == Position::IN_RELEASE_OBJECT && self->releaseDepth == 1) {
    switch (self->lastKey) {
      case LastKey::TAG_NAME:
        if (!copyExact(self->currentReleaseTag, sizeof(self->currentReleaseTag), value, len)) {
          self->currentReleaseInvalid = true;
        }
        break;
      case LastKey::RELEASE_NAME:
        if (!copyExact(self->currentReleaseName, sizeof(self->currentReleaseName), value, len)) {
          self->currentReleaseInvalid = true;
        }
        break;
      default:
        break;
    }
    self->lastKey = LastKey::NONE;
    return;
  }

  if (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1) {
    switch (self->lastKey) {
      case LastKey::ASSET_NAME:
        if (!copyExact(self->currentAssetName, sizeof(self->currentAssetName), value, len)) {
          self->currentAssetInvalid = true;
        }
        break;
      case LastKey::ASSET_DIGEST:
        if (!copyExact(self->currentAssetDigest, sizeof(self->currentAssetDigest), value, len)) {
          self->currentAssetInvalid = true;
        }
        break;
      case LastKey::ASSET_URL:
        if (!copyExact(self->currentAssetUrl, sizeof(self->currentAssetUrl), value, len)) {
          self->currentAssetInvalid = true;
        }
        break;
      case LastKey::ASSET_UPDATED_AT:
        if (!copyExact(self->currentAssetUpdatedAt, sizeof(self->currentAssetUpdatedAt), value, len)) {
          self->currentAssetInvalid = true;
        }
        break;
      default:
        break;
    }
    self->lastKey = LastKey::NONE;
  }
}

void ReleaseListParser::sOnNumber(void* ctx, const char* value, size_t len) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  if (self->position == Position::BEFORE_ROOT || self->position == Position::DONE) {
    self->rootError = true;
    self->position = Position::INVALID;
    return;
  }

  if (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1) {
    if (self->lastKey == LastKey::ASSET_SIZE) {
      if (!parseUnsignedSize(value, len, self->currentAssetSize)) {
        self->currentAssetInvalid = true;
      }
    }
    self->lastKey = LastKey::NONE;
  } else if (self->position == Position::IN_RELEASE_OBJECT && self->releaseDepth == 1) {
    self->lastKey = LastKey::NONE;
  }
}

void ReleaseListParser::sOnBool(void* ctx, bool value) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  if (self->position == Position::BEFORE_ROOT || self->position == Position::DONE) {
    self->rootError = true;
    self->position = Position::INVALID;
    return;
  }

  if (self->position == Position::IN_RELEASE_OBJECT && self->releaseDepth == 1) {
    if (self->lastKey == LastKey::PRERELEASE) {
      self->currentReleasePrerelease = value;
    } else if (self->lastKey == LastKey::DRAFT) {
      self->currentReleaseDraft = value;
    }
    self->lastKey = LastKey::NONE;
  } else if (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1) {
    self->lastKey = LastKey::NONE;
  }
}

void ReleaseListParser::sOnNull(void* ctx) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  if (self->position == Position::BEFORE_ROOT || self->position == Position::DONE) {
    self->rootError = true;
    self->position = Position::INVALID;
    return;
  }

  if ((self->position == Position::IN_RELEASE_OBJECT && self->releaseDepth == 1) ||
      (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1)) {
    self->lastKey = LastKey::NONE;
  }
}

void ReleaseListParser::sOnObjectStart(void* ctx) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  switch (self->position) {
    case Position::BEFORE_ROOT:
    case Position::DONE:
      // Root must be a JSON array (e.g. an error object like {"message":...} is rejected).
      self->rootError = true;
      self->position = Position::INVALID;
      break;
    case Position::IN_ROOT_ARRAY:
      self->position = Position::IN_RELEASE_OBJECT;
      self->releaseDepth = 1;
      self->lastKey = LastKey::NONE;
      self->resetCurrentRelease();
      break;
    case Position::IN_RELEASE_OBJECT:
      if (self->releaseDepth == 1) {
        if (self->lastKey == LastKey::TAG_NAME || self->lastKey == LastKey::RELEASE_NAME) {
          self->currentReleaseInvalid = true;
        }
        self->lastKey = LastKey::NONE;
      }
      self->releaseDepth++;
      break;
    case Position::IN_ASSETS_ARRAY:
      if (self->assetsArrayExtraDepth == 0) {
        self->position = Position::IN_ASSET_OBJECT;
        self->assetDepth = 1;
        self->lastKey = LastKey::NONE;
        self->resetCurrentAsset();
      } else {
        self->assetsArrayExtraDepth++;
      }
      break;
    case Position::IN_ASSET_OBJECT:
      if (self->assetDepth == 1) {
        if (self->lastKey == LastKey::ASSET_NAME || self->lastKey == LastKey::ASSET_URL ||
            self->lastKey == LastKey::ASSET_DIGEST || self->lastKey == LastKey::ASSET_UPDATED_AT ||
            self->lastKey == LastKey::ASSET_SIZE) {
          self->currentAssetInvalid = true;
        }
        self->lastKey = LastKey::NONE;
      }
      self->assetDepth++;
      break;
    case Position::INVALID:
      break;
  }
}

void ReleaseListParser::sOnObjectEnd(void* ctx) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  switch (self->position) {
    case Position::IN_RELEASE_OBJECT:
      if (self->releaseDepth == 1) {
        self->noteDroppedValueIfPending();
      }
      if (self->releaseDepth > 0) {
        self->releaseDepth--;
      }
      if (self->releaseDepth == 0) {
        self->commitRelease();
        self->position = Position::IN_ROOT_ARRAY;
      }
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSET_OBJECT:
      if (self->assetDepth == 1) {
        self->noteDroppedValueIfPending();
      }
      if (self->assetDepth > 0) {
        self->assetDepth--;
      }
      if (self->assetDepth == 0) {
        self->commitAsset();
        self->position = Position::IN_ASSETS_ARRAY;
      }
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSETS_ARRAY:
      if (self->assetsArrayExtraDepth > 0) {
        self->assetsArrayExtraDepth--;
      }
      break;
    default:
      self->rootError = true;
      self->position = Position::INVALID;
      break;
  }
}

void ReleaseListParser::sOnArrayStart(void* ctx) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  switch (self->position) {
    case Position::BEFORE_ROOT:
      self->position = Position::IN_ROOT_ARRAY;
      self->lastKey = LastKey::NONE;
      break;
    case Position::DONE:
    case Position::IN_ROOT_ARRAY:
      self->rootError = true;
      self->position = Position::INVALID;
      break;
    case Position::IN_RELEASE_OBJECT:
      if (self->releaseDepth == 1 && self->lastKey == LastKey::ASSETS) {
        self->position = Position::IN_ASSETS_ARRAY;
        self->assetsArrayExtraDepth = 0;
        self->lastKey = LastKey::NONE;
      } else {
        if (self->releaseDepth == 1 && (self->lastKey == LastKey::TAG_NAME || self->lastKey == LastKey::RELEASE_NAME)) {
          self->currentReleaseInvalid = true;
        }
        self->releaseDepth++;
        self->lastKey = LastKey::NONE;
      }
      break;
    case Position::IN_ASSETS_ARRAY:
      self->assetsArrayExtraDepth++;
      break;
    case Position::IN_ASSET_OBJECT:
      if (self->assetDepth == 1 &&
          (self->lastKey == LastKey::ASSET_NAME || self->lastKey == LastKey::ASSET_URL ||
           self->lastKey == LastKey::ASSET_DIGEST || self->lastKey == LastKey::ASSET_UPDATED_AT ||
           self->lastKey == LastKey::ASSET_SIZE)) {
        self->currentAssetInvalid = true;
      }
      self->assetDepth++;
      self->lastKey = LastKey::NONE;
      break;
    case Position::INVALID:
      break;
  }
}

void ReleaseListParser::sOnArrayEnd(void* ctx) {
  auto* self = static_cast<ReleaseListParser*>(ctx);

  switch (self->position) {
    case Position::IN_ROOT_ARRAY:
      self->position = Position::DONE;
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_RELEASE_OBJECT:
      if (self->releaseDepth > 1) {
        self->releaseDepth--;
      } else {
        self->rootError = true;
        self->position = Position::INVALID;
      }
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSETS_ARRAY:
      if (self->assetsArrayExtraDepth > 0) {
        self->assetsArrayExtraDepth--;
      } else {
        self->position = Position::IN_RELEASE_OBJECT;
      }
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSET_OBJECT:
      if (self->assetDepth > 1) {
        self->assetDepth--;
      } else {
        self->rootError = true;
        self->position = Position::INVALID;
      }
      self->lastKey = LastKey::NONE;
      break;
    default:
      self->rootError = true;
      self->position = Position::INVALID;
      break;
  }
}
