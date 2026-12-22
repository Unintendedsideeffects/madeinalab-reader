#pragma once

#include <HalStorage.h>
#include <WebServer.h>

#include <cstddef>
#include <memory>

#include "util/SafeReplace.h"

namespace network {

struct BufferedHttpUploadConfig {
  const char* logLabel = "UPLOAD";
  const char* storageTag = nullptr;
  const char* createFileError = "Failed to create file on SD card";
  const char* chunkWriteError = "Failed to write upload data";
  const char* finalWriteError = "Failed to write final upload data";
  const char* abortedError = "Upload aborted";
  bool logProgress = false;
  bool (*resolveTarget)(WebServer* server, const char* fileName, char* uploadPath, size_t uploadPathSize,
                        char* filePath, size_t filePathSize, char* error, size_t errorSize) = nullptr;
};

class BufferedHttpUploadSession {
 public:
  static constexpr size_t kBufferSize = 4096;
  static constexpr size_t kMaxUploadBytes = 512UL * 1024UL * 1024UL;
  static constexpr size_t kMaxFileNameLen = 256;
  static constexpr size_t kMaxUploadPathLen = 256;
  static constexpr size_t kMaxTargetFilePathLen = 512;
  static constexpr size_t kMaxWorkingFilePathLen = kMaxTargetFilePathLen + 24;
  static_assert(kMaxWorkingFilePathLen >= kMaxTargetFilePathLen + safe_replace::kMaxPathOverhead,
                "Working file path buffer must fit safe_replace staging path");
  static constexpr size_t kMaxErrorLen = 128;

  void handleUpload(WebServer* server, const BufferedHttpUploadConfig& config);
  void reset();

  bool succeeded() const { return uploadSuccess; }
  const char* fileName() const { return uploadFileName; }
  const char* uploadPath() const { return uploadPathValue; }
  const char* filePath() const { return targetFilePath; }
  const char* error() const { return uploadError; }
  size_t size() const { return uploadSize; }

 private:
  bool flushBuffer(const char* logLabel);

  HalFile uploadFile;
  char uploadFileName[kMaxFileNameLen] = {};
  char uploadPathValue[kMaxUploadPathLen] = "/";
  char targetFilePath[kMaxTargetFilePathLen] = {};
  char tempFilePath[kMaxWorkingFilePathLen] = {};
  size_t uploadSize = 0;
  bool hasExpectedSize = false;
  size_t expectedSize = 0;
  bool uploadSuccess = false;
  char uploadError[kMaxErrorLen] = {};
  std::unique_ptr<uint8_t[]> uploadBuffer;
  size_t uploadBufferPos = 0;
  unsigned long uploadStartTime = 0;
  unsigned long totalWriteTime = 0;
  size_t writeCount = 0;
  size_t uploadLastLoggedSize = 0;
};

BufferedHttpUploadSession& sharedBufferedHttpUploadSession();

}  // namespace network
