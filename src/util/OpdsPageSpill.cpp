#include "util/OpdsPageSpill.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Serialization.h>

#include <algorithm>
#include <string>
#include <utility>

#include "SpiBusMutex.h"

namespace opds_page_spill {
namespace {

constexpr const char* kLogTag = "OPDS_SPILL";
constexpr uint8_t kFlagCatalogTruncated = 1u << 0;
constexpr uint8_t kFlagShowingCached = 1u << 1;
constexpr uint8_t kKnownFlagsMask = kFlagCatalogTruncated | kFlagShowingCached;

bool writeBoundedString(serialization::BufferedWriter& writer, const std::string& s) {
  if (s.size() > kMaxStringBytes) {
    return false;
  }
  serialization::writeString(writer, s);
  return !writer.failed();
}

bool readBoundedString(serialization::BufferedReader& reader, std::string& out) {
  uint32_t len = 0;
  if (!serialization::readPod(reader, len)) {
    return false;
  }
  if (len > kMaxStringBytes) {
    return false;
  }
  if (len == 0) {
    out.clear();
    return true;
  }
  out.resize(len);
  return reader.read(&out[0], len) == static_cast<int>(len);
}

void ensureParentDir(const char* path) {
  const std::string p(path);
  const size_t slash = p.find_last_of('/');
  if (slash != std::string::npos && slash > 0) {
    Storage.mkdir(p.substr(0, slash).c_str());
  }
}

}  // namespace

bool save(const PageState& state, const char* path) {
  return save(state.entries, state.selectorIndex, state.catalogTruncated, state.showingCachedCatalog, path);
}

bool save(const std::vector<OpdsEntry>& entries, const int selectorIndex, const bool catalogTruncated,
          const bool showingCachedCatalog, const char* path) {
  if (path == nullptr || path[0] == '\0') {
    return false;
  }
  if (entries.size() > kMaxEntries) {
    LOG_WRN(kLogTag, "Refusing to spill %zu entries (cap %zu)", entries.size(), kMaxEntries);
    return false;
  }
  if (std::any_of(entries.begin(), entries.end(), [](const OpdsEntry& entry) {
        return entry.title.size() > kMaxStringBytes || entry.author.size() > kMaxStringBytes ||
               entry.href.size() > kMaxStringBytes || entry.id.size() > kMaxStringBytes;
      })) {
    LOG_WRN(kLogTag, "Refusing to spill oversized entry string");
    return false;
  }

  SpiBusMutex::Guard guard;
  ensureParentDir(path);

  HalFile file;
  if (!Storage.openFileForWrite(kLogTag, path, file)) {
    return false;
  }

  bool ok = true;
  {
    serialization::BufferedWriter writer(file);
    const uint8_t flags =
        (catalogTruncated ? kFlagCatalogTruncated : 0u) | (showingCachedCatalog ? kFlagShowingCached : 0u);
    const auto sel = static_cast<int32_t>(selectorIndex);
    const auto count = static_cast<uint32_t>(entries.size());

    serialization::writePod(writer, kMagic);
    serialization::writePod(writer, kVersion);
    serialization::writePod(writer, flags);
    serialization::writePod(writer, sel);
    serialization::writePod(writer, count);
    if (writer.failed()) {
      ok = false;
    }

    for (size_t i = 0; ok && i < entries.size(); ++i) {
      const auto& entry = entries[i];
      const uint8_t typeByte = (entry.type == OpdsEntryType::BOOK) ? 1u : 0u;
      serialization::writePod(writer, typeByte);
      if (writer.failed() || !writeBoundedString(writer, entry.title) || !writeBoundedString(writer, entry.author) ||
          !writeBoundedString(writer, entry.href) || !writeBoundedString(writer, entry.id)) {
        ok = false;
      }
    }

    if (ok && (!writer.flush() || writer.failed())) {
      ok = false;
    }
  }

  file.close();
  if (!ok) {
    Storage.remove(path);
  }
  return ok;
}

bool load(PageState& out, const char* path) {
  if (path == nullptr || path[0] == '\0') {
    return false;
  }

  SpiBusMutex::Guard guard;
  HalFile file;
  if (!Storage.openFileForRead(kLogTag, path, file)) {
    return false;
  }

  serialization::BufferedReader reader(file);

  uint32_t magic = 0;
  uint16_t version = 0;
  uint8_t flags = 0;
  int32_t selectorIndex = 0;
  uint32_t count = 0;

  if (!serialization::readPod(reader, magic) || magic != kMagic || !serialization::readPod(reader, version) ||
      version != kVersion || !serialization::readPod(reader, flags) || (flags & ~kKnownFlagsMask) != 0 ||
      !serialization::readPod(reader, selectorIndex) || !serialization::readPod(reader, count) || count > kMaxEntries) {
    file.close();
    return false;
  }

  PageState parsed;
  parsed.catalogTruncated = (flags & kFlagCatalogTruncated) != 0;
  parsed.showingCachedCatalog = (flags & kFlagShowingCached) != 0;
  parsed.entries.reserve(count);

  for (uint32_t i = 0; i < count; ++i) {
    uint8_t typeByte = 0;
    if (!serialization::readPod(reader, typeByte) || typeByte > 1u) {
      file.close();
      return false;
    }
    OpdsEntry entry;
    entry.type = (typeByte == 1u) ? OpdsEntryType::BOOK : OpdsEntryType::NAVIGATION;
    if (!readBoundedString(reader, entry.title) || !readBoundedString(reader, entry.author) ||
        !readBoundedString(reader, entry.href) || !readBoundedString(reader, entry.id)) {
      file.close();
      return false;
    }
    parsed.entries.push_back(std::move(entry));
  }

  file.close();

  if (parsed.entries.empty()) {
    parsed.selectorIndex = 0;
  } else if (selectorIndex < 0) {
    parsed.selectorIndex = 0;
  } else if (static_cast<size_t>(selectorIndex) >= parsed.entries.size()) {
    parsed.selectorIndex = static_cast<int>(parsed.entries.size() - 1);
  } else {
    parsed.selectorIndex = static_cast<int>(selectorIndex);
  }

  out = std::move(parsed);
  return true;
}

void remove(const char* path) {
  if (path == nullptr || path[0] == '\0') {
    return;
  }
  SpiBusMutex::Guard guard;
  Storage.remove(path);
}

}  // namespace opds_page_spill
