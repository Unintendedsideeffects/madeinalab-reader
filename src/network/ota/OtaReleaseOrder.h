#pragma once

#include <ReleaseListParser.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "util/FirmwareVersion.h"

namespace ota_release {

enum class VersionRelation : uint8_t {
  Older,
  Same,
  Newer,
  Unknown,
};

inline const char* variantSlug(const ReleaseVariant variant) {
  switch (variant) {
    case ReleaseVariant::Standard:
      return "standard";
    case ReleaseVariant::Full:
      return "full";
    case ReleaseVariant::Lean:
      return "lean";
  }
  return "standard";
}

inline std::string formatBundleId(const std::string& tagName, const ReleaseVariant variant) {
  return tagName + "/" + variantSlug(variant);
}

// Extract "YYYY-MM-DD" from an ISO-8601 timestamp (e.g. "2026-12-22T03:15:42Z").
inline std::string formatIsoDate(const std::string& updatedAt) {
  if (updatedAt.size() < 10) {
    return "";
  }
  auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
  if (isDigit(updatedAt[0]) && isDigit(updatedAt[1]) && isDigit(updatedAt[2]) && isDigit(updatedAt[3]) &&
      updatedAt[4] == '-' && isDigit(updatedAt[5]) && isDigit(updatedAt[6]) && updatedAt[7] == '-' &&
      isDigit(updatedAt[8]) && isDigit(updatedAt[9])) {
    return updatedAt.substr(0, 10);
  }
  return "";
}

// Pure older/same/newer decision between a candidate release version and the
// currently installed version (CROSSPOINT_VERSION).
//
// - Identical non-empty strings -> Same.
// - Valid canonical versions: compare core/channel/build via firmware_version.
//   Profile suffixes (-full/-lean/-sim) are ignored by firmware_version::parse,
//   so a build matches its own release regardless of profile suffix.
//   Distinct same-rank channels (e.g. dev vs nightly on the same core) have
//   incomparable build IDs and return Unknown rather than Same.
// - Malformed or unknown versions -> Unknown.
inline VersionRelation compareToInstalled(const char* candidateVersion, const char* installedVersion) {
  if (candidateVersion == nullptr || installedVersion == nullptr || candidateVersion[0] == '\0' ||
      installedVersion[0] == '\0') {
    return VersionRelation::Unknown;
  }

  if (strcmp(candidateVersion, installedVersion) == 0) {
    return VersionRelation::Same;
  }

  const firmware_version::Version cand = firmware_version::parse(candidateVersion);
  const firmware_version::Version inst = firmware_version::parse(installedVersion);
  if (!cand.valid || !inst.valid) {
    return VersionRelation::Unknown;
  }

  const int cmp = firmware_version::compare(cand, inst);
  if (cmp < 0) {
    return VersionRelation::Older;
  }
  if (cmp > 0) {
    return VersionRelation::Newer;
  }
  // Equal rank and core: only Same if the channel matches (dev vs nightly use
  // incompatible build IDs and compare as 0 in firmware_version::compare).
  return cand.channel == inst.channel ? VersionRelation::Same : VersionRelation::Unknown;
}

// Map the trailing profile suffix of a canonical installed version string
// (MAJOR.MINOR.PATCH[-CHANNEL][+BUILD][-PROFILE]) to its ReleaseVariant.
// No suffix or "-standard" -> Standard, "-full" -> Full, "-lean" -> Lean;
// any other suffix (e.g. -slim, -custom, -sim) or non-canonical string returns
// false.
inline bool parseInstalledVariant(const char* installedVersion, ReleaseVariant& outVariant) {
  if (installedVersion == nullptr || installedVersion[0] == '\0') {
    return false;
  }
  if (!firmware_version::parse(installedVersion).valid) {
    return false;
  }

  const char* s = installedVersion;
  auto skipDigits = [&s]() {
    while (*s >= '0' && *s <= '9') {
      ++s;
    }
  };

  skipDigits();
  if (*s == '.') ++s;
  skipDigits();
  if (*s == '.') ++s;
  skipDigits();

  if (*s == '-') {
    ++s;
    if (strncmp(s, "dev", 3) == 0) {
      s += 3;
    } else if (strncmp(s, "nightly", 7) == 0) {
      s += 7;
    } else if (strncmp(s, "rc", 2) == 0) {
      s += 2;
    } else {
      return false;
    }
  }

  if (*s == '+') {
    ++s;
    skipDigits();
  }

  if (*s == '\0') {
    outVariant = ReleaseVariant::Standard;
    return true;
  }

  if (*s != '-') {
    return false;
  }
  ++s;

  if (strcmp(s, "standard") == 0) {
    outVariant = ReleaseVariant::Standard;
    return true;
  }
  if (strcmp(s, "full") == 0) {
    outVariant = ReleaseVariant::Full;
    return true;
  }
  if (strcmp(s, "lean") == 0) {
    outVariant = ReleaseVariant::Lean;
    return true;
  }
  return false;
}

// True only if candidateVersion matches installedVersion AND installedVersion's
// profile suffix maps to candidateVariant.
inline bool isInstalledBuild(const char* candidateVersion, const ReleaseVariant candidateVariant,
                             const char* installedVersion) {
  if (compareToInstalled(candidateVersion, installedVersion) != VersionRelation::Same) {
    return false;
  }
  ReleaseVariant installedVariant = ReleaseVariant::Standard;
  return parseInstalledVariant(installedVersion, installedVariant) && installedVariant == candidateVariant;
}

// Strict weak ordering for the picker list: newest first by asset updated_at,
// then Standard < Full < Lean, then tagName and assetName for determinism.
template <typename Entry>
bool compareByUpdatedAtDesc(const Entry& a, const Entry& b) {
  const std::string aDate(a.updatedAt);
  const std::string bDate(b.updatedAt);
  if (aDate != bDate) {
    if (aDate.empty()) return false;
    if (bDate.empty()) return true;
    return aDate > bDate;
  }
  if (a.variant != b.variant) {
    return static_cast<uint8_t>(a.variant) < static_cast<uint8_t>(b.variant);
  }
  const std::string aTag(a.tagName);
  const std::string bTag(b.tagName);
  if (aTag != bTag) {
    return aTag < bTag;
  }
  return std::string(a.assetName) < std::string(b.assetName);
}

template <typename Container>
void sortByUpdatedAtDesc(Container& entries) {
  std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return compareByUpdatedAtDesc(a, b); });
}

// Pick the newest installable entry by firmware_version::compare (for web check).
// Returns -1 if no installable entry exists.
template <typename Container>
int findNewestInstallableIndex(const Container& entries) {
  int bestIdx = -1;
  firmware_version::Version bestVer{};

  for (size_t i = 0; i < entries.size(); ++i) {
    const auto& entry = entries[i];
    if (!entry.installable) {
      continue;
    }
    const firmware_version::Version candVer = firmware_version::parse(entry.version);
    if (bestIdx < 0) {
      bestIdx = static_cast<int>(i);
      bestVer = candVer;
      continue;
    }
    const int cmp = firmware_version::compare(candVer, bestVer);
    if (cmp > 0) {
      bestIdx = static_cast<int>(i);
      bestVer = candVer;
    } else if (cmp == 0) {
      const auto& bestEntry = entries[static_cast<size_t>(bestIdx)];
      // Prefer Standard variant on version ties, then newer updated_at.
      if (static_cast<uint8_t>(entry.variant) < static_cast<uint8_t>(bestEntry.variant) ||
          (entry.variant == bestEntry.variant && entry.updatedAt > bestEntry.updatedAt)) {
        bestIdx = static_cast<int>(i);
        bestVer = candVer;
      }
    }
  }
  return bestIdx;
}

}  // namespace ota_release
