#pragma once

#include <Arduino.h>
#include <ReleaseListParser.h>

#include <atomic>
#include <cstddef>
#include <string>
#include <vector>

#include "network/http/FetchFailure.h"

class OtaUpdater {
 public:
  struct ReleaseEntry {
    std::string tagName;
    std::string releaseName;
    std::string version;
    std::string assetName;
    std::string downloadUrl;
    std::string digest;
    std::string updatedAt;
    size_t size = 0;
    ReleaseVariant variant = ReleaseVariant::Standard;
    bool prerelease = false;
    bool installable = true;
  };

 private:
  bool updateAvailable = false;
  bool releaseSelected = false;
  bool releasesTruncated = false;
  std::string latestVersion;
  std::string otaUrl;
  size_t otaSize = 0;
  size_t processedSize = 0;
  size_t totalSize = 0;
  bool render = false;
  int lastHttpStatus = 0;
  const std::atomic<bool>* cancelRequested = nullptr;
  std::vector<ReleaseEntry> releases;
  ReleaseEntry selectedEntry;
  String selectedBundleId;
  String selectedChecksum;
  String lastError;

 public:
  using ProgressCallback = void (*)(void* ctx);

  enum OtaUpdaterError {
    OK = 0,
    NO_UPDATE,
    HTTP_ERROR,
    JSON_PARSE_ERROR,
    UPDATE_OLDER_ERROR,
    INTERNAL_UPDATE_ERROR,
    OOM_ERROR,
    WRONG_DEVICE_ERROR,
    UNVERIFIED_ERROR,
  };

  size_t getOtaSize() const { return otaSize; }

  size_t getProcessedSize() const { return processedSize; }

  size_t getTotalSize() const { return totalSize; }

  bool getRender() const { return render; }

  bool willFactoryResetOnInstall() const { return false; }

  OtaUpdater() = default;
  bool isUpdateNewer() const;
  const std::string& getLatestVersion() const;
  http_fetch::Reason loadReleases();
  const std::vector<ReleaseEntry>& getReleases() const;
  bool areReleasesTruncated() const { return releasesTruncated; }
  bool selectRelease(size_t index);
  const ReleaseEntry& getSelectedRelease() const { return selectedEntry; }
  bool hasSelectedRelease() const { return releaseSelected; }
  OtaUpdaterError checkForUpdate();
  OtaUpdaterError installUpdate();
  const String& getLastError() const;
  int getLastHttpStatus() const { return lastHttpStatus; }
  void setCancelFlag(const std::atomic<bool>* cancelFlag) { cancelRequested = cancelFlag; }
};
