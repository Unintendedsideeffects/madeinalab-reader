#include "util/JsonFileSave.h"

#include <HalStorage.h>
#include <HeapGuard.h>
#include <Logging.h>
#include <Serialization.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace json_file_save {
namespace {

constexpr size_t kTmpPathBufSize = 256;

void logSaveError([[maybe_unused]] const char* tag, [[maybe_unused]] const char* path,
                  [[maybe_unused]] const char* reason) {
  LOG_ERR(tag, "JSON save failed: %s (free=%u largest=%u, path=%s)", reason,
          static_cast<unsigned>(heapguard::freeBytes()), static_cast<unsigned>(heapguard::largestBlock()),
          path != nullptr ? path : "");
}

class BufferedJsonWriter {
 public:
  explicit BufferedJsonWriter(serialization::BufferedWriter& writer) : writer_(writer) {}

  size_t write(uint8_t c) {
    if (writer_.failed()) {
      return 0;
    }
    return writer_.write(&c, 1);
  }

  size_t write(const uint8_t* buffer, size_t length) {
    if (writer_.failed() || length == 0) {
      return 0;
    }
    return writer_.write(buffer, length);
  }

 private:
  serialization::BufferedWriter& writer_;
};

}  // namespace

bool save(const JsonDocument& doc, const char* path, const char* tag) {
  const char* logTag = (tag != nullptr && tag[0] != '\0') ? tag : "JSON";

  if (path == nullptr || path[0] == '\0') {
    logSaveError(logTag, path, "empty path");
    return false;
  }

  if (doc.overflowed()) {
    logSaveError(logTag, path, "JsonDocument overflowed");
    return false;
  }

  char tmpPath[kTmpPathBufSize];
  const int tmpLen = std::snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);
  if (tmpLen < 0 || static_cast<size_t>(tmpLen) >= sizeof(tmpPath)) {
    logSaveError(logTag, path, "temp path truncated");
    return false;
  }

  const size_t expectedBytes = measureJson(doc);
  const char* failureReason = nullptr;

  {
    HalFile file;
    if (!Storage.openFileForWrite(logTag, tmpPath, file)) {
      logSaveError(logTag, path, "open temp failed");
      return false;
    }

    size_t written = 0;
    bool flushOk = false;
    bool writerFailed = false;
    {
      serialization::BufferedWriter buffered(file);
      BufferedJsonWriter writer(buffered);
      written = serializeJson(doc, writer);
      flushOk = buffered.flush();
      writerFailed = buffered.failed();
    }

    if (written != expectedBytes) {
      failureReason = "short write";
    } else if (!flushOk || writerFailed) {
      failureReason = "flush failed";
    }

    const bool syncOk = (failureReason == nullptr) ? file.sync() : false;
    if (failureReason == nullptr && !syncOk) {
      failureReason = "sync failed";
    }

    const bool closeOk = file.close();
    if (failureReason == nullptr && !closeOk) {
      failureReason = "close failed";
    }
  }

  if (failureReason != nullptr) {
    Storage.remove(tmpPath);
    logSaveError(logTag, path, failureReason);
    return false;
  }

  if (Storage.exists(path) && !Storage.remove(path)) {
    Storage.remove(tmpPath);
    logSaveError(logTag, path, "remove old failed");
    return false;
  }

  if (!Storage.rename(tmpPath, path)) {
    // Leave tmpPath intact so JsonSettingsIO::recoverInterruptedSave promotes it at next load.
    logSaveError(logTag, path, "rename failed");
    return false;
  }

  return true;
}

}  // namespace json_file_save
