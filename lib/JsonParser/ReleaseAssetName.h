#pragma once

#include <cstddef>
#include <cstring>

namespace release_asset {

// Matches CI/release standard firmware asset names:
//   firmware-<8 digits>-<7+ hex chars>.bin
inline bool isVersionedFirmwareBin(const char* name) {
  if (name == nullptr) {
    return false;
  }

  constexpr char prefix[] = "firmware-";
  constexpr char suffix[] = ".bin";
  constexpr size_t dateLength = 8;
  constexpr size_t minShaLength = 7;
  const size_t prefixLength = strlen(prefix);
  const size_t suffixLength = strlen(suffix);
  const size_t nameLength = strlen(name);
  const size_t minLength = prefixLength + dateLength + 1 + minShaLength + suffixLength;

  if (nameLength < minLength || strncmp(name, prefix, prefixLength) != 0 ||
      strcmp(name + nameLength - suffixLength, suffix) != 0 || name[prefixLength + dateLength] != '-') {
    return false;
  }

  for (size_t i = prefixLength; i < prefixLength + dateLength; ++i) {
    if (name[i] < '0' || name[i] > '9') {
      return false;
    }
  }

  for (size_t i = prefixLength + dateLength + 1; i < nameLength - suffixLength; ++i) {
    const char ch = name[i];
    const bool isHex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
    if (!isHex) {
      return false;
    }
  }

  return true;
}

}  // namespace release_asset
