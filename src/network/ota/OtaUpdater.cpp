#include "network/ota/OtaUpdater.h"

#include <HalGPIO.h>
#include <HttpHeader.h>
#include <Logging.h>
#include <Memory.h>
#include <ReleaseListParser.h>
#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_https_ota.h>
#include <esp_ota_ops.h>
#include <esp_tls.h>
#include <esp_wifi.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstring>

#include "CrossPointSettings.h"
#include "network/http/HttpDownloader.h"
#include "network/ota/FirmwareFlasher.h"
#include "network/ota/OtaReleaseOrder.h"
#include "util/FirmwareVersion.h"
#include "util/TimeSync.h"

namespace {
constexpr char releasesApiUrl[] =
    "https://api.github.com/repos/Unintendedsideeffects/madeinalab-reader/releases?per_page=20";
constexpr uint32_t otaNoProgressTimeoutMs = 45000;
constexpr uint8_t otaMaxAttempts = 3;
constexpr uint32_t otaRetryBackoffBaseMs = 1000;
constexpr size_t sha256DigestBytes = 32;

bool otaCanceled(const std::atomic<bool>* cancelFlag) {
  return cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire);
}

int hexNibble(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseSha256Hex(const String& checksum, uint8_t outDigest[sha256DigestBytes]) {
  String normalized = checksum;
  normalized.trim();
  if (normalized.startsWith("sha256:") || normalized.startsWith("SHA256:")) {
    normalized = normalized.substring(7);
  }
  normalized.trim();

  if (normalized.length() != static_cast<int>(sha256DigestBytes * 2)) {
    return false;
  }

  for (size_t i = 0; i < sha256DigestBytes; ++i) {
    const int hi = hexNibble(normalized[2 * i]);
    const int lo = hexNibble(normalized[2 * i + 1]);
    if (hi < 0 || lo < 0) {
      return false;
    }
    outDigest[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  return true;
}

String digestToHex(const uint8_t digest[sha256DigestBytes]) {
  static constexpr char kHex[] = "0123456789abcdef";
  char out[sha256DigestBytes * 2 + 1] = {0};
  for (size_t i = 0; i < sha256DigestBytes; ++i) {
    out[2 * i] = kHex[digest[i] >> 4];
    out[2 * i + 1] = kHex[digest[i] & 0x0F];
  }
  return String(out);
}

bool calculatePartitionSha256(const esp_partition_t* partition, size_t imageSize,
                              uint8_t outDigest[sha256DigestBytes]) {
  if (partition == nullptr || imageSize == 0) {
    return false;
  }

  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  if (mbedtls_sha256_starts_ret(&ctx, 0) != 0) {
    mbedtls_sha256_free(&ctx);
    return false;
  }

  constexpr size_t readChunkSize = 1024;
  uint8_t chunkBuf[readChunkSize];
  size_t offset = 0;
  while (offset < imageSize) {
    const size_t toRead = std::min(readChunkSize, imageSize - offset);
    const esp_err_t readErr = esp_partition_read(partition, offset, chunkBuf, toRead);
    if (readErr != ESP_OK) {
      mbedtls_sha256_free(&ctx);
      return false;
    }
    if (mbedtls_sha256_update_ret(&ctx, chunkBuf, toRead) != 0) {
      mbedtls_sha256_free(&ctx);
      return false;
    }
    offset += toRead;
  }

  const bool ok = mbedtls_sha256_finish_ret(&ctx, outDigest) == 0;
  mbedtls_sha256_free(&ctx);
  return ok;
}

bool verifyPartitionChecksum(const esp_partition_t* partition, const String& expectedChecksum, size_t imageSize,
                             String& outError) {
  uint8_t expectedDigest[sha256DigestBytes] = {0};
  if (!parseSha256Hex(expectedChecksum, expectedDigest)) {
    outError = "Invalid release checksum metadata";
    return false;
  }

  uint8_t actualDigest[sha256DigestBytes] = {0};
  if (!calculatePartitionSha256(partition, imageSize, actualDigest)) {
    outError = "Failed to verify installed image checksum";
    return false;
  }

  if (memcmp(expectedDigest, actualDigest, sha256DigestBytes) != 0) {
    outError = "Installed image checksum mismatch";
    LOG_ERR("OTA", "Checksum mismatch. expected=%s actual=%s", expectedChecksum.c_str(),
            digestToHex(actualDigest).c_str());
    return false;
  }

  return true;
}

/*
 * When esp_crt_bundle.h included, it is pointing wrong header file
 * which is something under WifiClientSecure because of our framework based on arduino platform.
 * To manage this obstacle, don't include anything, just extern and it will point correct one.
 */
extern "C" {
extern esp_err_t esp_crt_bundle_attach(void* conf);
}

struct OtaTlsErrorState {
  int espTlsErr = 0;
  int mbedtlsErr = 0;
  int certFlags = 0;
};

esp_err_t otaTlsEventHandler(esp_http_client_event_t* evt) {
  if (!evt || !evt->user_data || !evt->data) {
    return ESP_OK;
  }
  if (evt->event_id != HTTP_EVENT_ERROR && evt->event_id != HTTP_EVENT_DISCONNECTED) {
    return ESP_OK;
  }
  auto* state = static_cast<OtaTlsErrorState*>(evt->user_data);
  int mbedtlsErr = 0;
  int certFlags = 0;
  const esp_err_t tlsErr =
      esp_tls_get_and_clear_last_error(static_cast<esp_tls_error_handle_t>(evt->data), &mbedtlsErr, &certFlags);
  if (state->espTlsErr == 0 && tlsErr != ESP_OK) {
    state->espTlsErr = static_cast<int>(tlsErr);
  }
  if (state->mbedtlsErr == 0 && mbedtlsErr != 0) {
    state->mbedtlsErr = mbedtlsErr;
  }
  if (state->certFlags == 0 && certFlags != 0) {
    state->certFlags = certFlags;
  }
  return ESP_OK;
}

esp_err_t http_client_set_header_cb(esp_http_client_handle_t http_client) {
  return esp_http_client_set_header(http_client, "User-Agent", "CrossPoint-ESP32-" CROSSPOINT_VERSION);
}

size_t getMaxOtaPartitionSize() {
  const esp_partition_t* partition = esp_ota_get_next_update_partition(nullptr);
  if (partition) {
    return partition->size;
  }
  return 0;
}

OtaUpdater::OtaUpdaterError mapFetchReasonToError(const http_fetch::Reason reason) {
  switch (reason) {
    case http_fetch::Reason::Ok:
      return OtaUpdater::OK;
    case http_fetch::Reason::LowMemory:
    case http_fetch::Reason::AllocationFailure:
      return OtaUpdater::OOM_ERROR;
    case http_fetch::Reason::InvalidXml:
      return OtaUpdater::JSON_PARSE_ERROR;
    case http_fetch::Reason::Connect:
    case http_fetch::Reason::TlsHandshake:
    case http_fetch::Reason::HttpStatus:
    case http_fetch::Reason::Authentication:
    case http_fetch::Reason::IncompleteBody:
      return OtaUpdater::HTTP_ERROR;
    case http_fetch::Reason::Aborted:
    case http_fetch::Reason::Unknown:
      return OtaUpdater::INTERNAL_UPDATE_ERROR;
  }
  return OtaUpdater::INTERNAL_UPDATE_ERROR;
}

String describeFetchReason(const http_fetch::Reason reason, const int httpStatus) {
  if (httpStatus == 403 || httpStatus == 429) {
    return String("GitHub API rate limit (HTTP ") + httpStatus + ")";
  }
  switch (reason) {
    case http_fetch::Reason::LowMemory:
    case http_fetch::Reason::AllocationFailure:
      return "Not enough free memory for OTA check";
    case http_fetch::Reason::Connect:
      return "Could not connect to GitHub";
    case http_fetch::Reason::TlsHandshake:
      return "TLS handshake failed";
    case http_fetch::Reason::IncompleteBody:
      return "Incomplete response from GitHub";
    case http_fetch::Reason::InvalidXml:
      return "Invalid release list metadata";
    case http_fetch::Reason::Authentication:
    case http_fetch::Reason::HttpStatus:
      return String("GitHub returned HTTP ") + httpStatus;
    case http_fetch::Reason::Aborted:
      return "Update check canceled";
    case http_fetch::Reason::Ok:
    case http_fetch::Reason::Unknown:
      return "Update check failed";
  }
  return "Update check failed";
}

}  // namespace

http_fetch::Reason OtaUpdater::loadReleases() {
  releases.clear();
  releasesTruncated = false;
  lastError.clear();
  lastHttpStatus = 0;

  if (otaCanceled(cancelRequested)) {
    lastError = "Update check canceled";
    return http_fetch::Reason::Aborted;
  }

  auto parser = makeUniqueNoThrow<ReleaseListParser>();
  if (!parser) {
    LOG_ERR("OTA", "OOM allocating ReleaseListParser (free=%u, largest=%u)", static_cast<unsigned>(ESP.getFreeHeap()),
            static_cast<unsigned>(ESP.getMaxAllocHeap()));
    lastError = "Not enough free memory for OTA check";
    return http_fetch::Reason::LowMemory;
  }

  const HttpHeader headers[] = {{"Accept", "application/vnd.github+json"}};
  bool parserErrored = false;

  const http_fetch::Result fetchResult = HttpDownloader::fetchUrlResult(
      releasesApiUrl,
      [&](const uint8_t* data, const size_t len) -> bool {
        if (otaCanceled(cancelRequested)) {
          return false;
        }
        parser->feed(reinterpret_cast<const char*>(data), len);
        if (parser->hasError()) {
          parserErrored = true;
          return false;
        }
        return true;
      },
      "", "", true, headers, sizeof(headers) / sizeof(headers[0]));

  lastHttpStatus = fetchResult.httpStatus;

  if (otaCanceled(cancelRequested)) {
    lastError = "Update check canceled";
    return http_fetch::Reason::Aborted;
  }
  if (parserErrored || parser->hasError()) {
    LOG_ERR("OTA", "Release list JSON parse error");
    lastError = "Invalid release list metadata";
    return http_fetch::Reason::InvalidXml;
  }
  if (!fetchResult.ok()) {
    lastError = describeFetchReason(fetchResult.reason, fetchResult.httpStatus);
    return fetchResult.reason;
  }
  if (!parser->isComplete()) {
    LOG_ERR("OTA", "Release list JSON truncated before end of array");
    lastError = "Incomplete response from GitHub";
    return http_fetch::Reason::IncompleteBody;
  }

  const size_t maxPartitionSize = getMaxOtaPartitionSize();
  const size_t count = parser->getEntryCount();
  releases.reserve(count);

  for (size_t i = 0; i < count; ++i) {
    const ReleaseAssetEntry& src = parser->getEntry(i);
    ReleaseEntry dst;
    dst.tagName = src.tagName;
    dst.releaseName = src.releaseName;
    dst.version = src.version();
    dst.assetName = src.assetName;
    dst.downloadUrl = src.downloadUrl;
    dst.digest = src.digest;
    dst.updatedAt = src.updatedAt;
    dst.size = src.size;
    dst.variant = src.variant;
    dst.prerelease = src.prerelease;
    dst.installable = (maxPartitionSize == 0 || dst.size <= maxPartitionSize);
    releases.push_back(std::move(dst));
  }

  releasesTruncated = parser->isTruncated();
  parser.reset();

  ota_release::sortByUpdatedAtDesc(releases);

  LOG_INF("OTA", "Loaded %zu release asset(s)%s", releases.size(), releasesTruncated ? " (capped)" : "");
  return http_fetch::Reason::Ok;
}

const std::vector<OtaUpdater::ReleaseEntry>& OtaUpdater::getReleases() const { return releases; }

bool OtaUpdater::selectRelease(const size_t index) {
  if (index >= releases.size()) {
    lastError = "Selected release unavailable";
    return false;
  }

  const ReleaseEntry& entry = releases[index];
  if (!entry.installable) {
    lastError = "Update too large for OTA partition";
    return false;
  }

  selectedEntry = entry;
  releaseSelected = true;
  updateAvailable = true;
  latestVersion = entry.version;
  otaUrl = entry.downloadUrl;
  otaSize = entry.size;
  totalSize = entry.size;
  selectedChecksum = entry.digest.c_str();
  const std::string bundleId = ota_release::formatBundleId(entry.tagName, entry.variant);
  selectedBundleId = bundleId.c_str();

  strncpy(SETTINGS.selectedOtaBundle, bundleId.c_str(), sizeof(SETTINGS.selectedOtaBundle) - 1);
  SETTINGS.selectedOtaBundle[sizeof(SETTINGS.selectedOtaBundle) - 1] = '\0';
  const bool saved = SETTINGS.saveToFile();
  if (!saved) {
    LOG_WRN("OTA", "Failed to persist selected release bundle to SD card");
  }

  return true;
}

OtaUpdater::OtaUpdaterError OtaUpdater::checkForUpdate() {
  if (otaCanceled(cancelRequested)) {
    lastError = "Update canceled";
    return INTERNAL_UPDATE_ERROR;
  }

  updateAvailable = false;
  releaseSelected = false;
  latestVersion.clear();
  otaUrl.clear();
  selectedChecksum.clear();
  selectedBundleId.clear();
  lastError.clear();
  otaSize = 0;
  totalSize = 0;

  const http_fetch::Reason reason = loadReleases();
  if (reason != http_fetch::Reason::Ok) {
    return mapFetchReasonToError(reason);
  }

  if (releases.empty()) {
    lastError = "No installable releases found";
    return NO_UPDATE;
  }

  const int bestIdx = ota_release::findNewestInstallableIndex(releases);
  if (bestIdx < 0) {
    lastError = "Update too large for OTA partition";
    return NO_UPDATE;
  }

  const ReleaseEntry& best = releases[static_cast<size_t>(bestIdx)];
  latestVersion = best.version;
  otaUrl = best.downloadUrl;
  otaSize = best.size;
  totalSize = best.size;
  selectedChecksum = best.digest.c_str();
  updateAvailable = true;

  LOG_DBG("OTA", "Newest release from list: %s (%s)", latestVersion.c_str(), best.assetName.c_str());
  return OK;
}

const String& OtaUpdater::getLastError() const { return lastError; }

bool OtaUpdater::isUpdateNewer() const {
  if (!updateAvailable || latestVersion.empty()) {
    return false;
  }
  return ota_release::compareToInstalled(latestVersion.c_str(), CROSSPOINT_VERSION) ==
         ota_release::VersionRelation::Newer;
}

const std::string& OtaUpdater::getLatestVersion() const { return latestVersion; }

OtaUpdater::OtaUpdaterError OtaUpdater::installUpdate() {
  lastError.clear();
  processedSize = 0;
  totalSize = otaSize;
  render = false;

  if (otaCanceled(cancelRequested)) {
    lastError = "Update canceled";
    return INTERNAL_UPDATE_ERROR;
  }

  if (otaUrl.empty()) {
    lastError = "No release selected";
    return INTERNAL_UPDATE_ERROR;
  }

  // An explicitly selected release may be older than or equal to the installed
  // version (downgrade / reinstall / profile switch). Automatic checks still
  // require a strictly newer version.
  if (!releaseSelected && !isUpdateNewer()) {
    lastError = "No newer update available";
    return UPDATE_OLDER_ERROR;
  }

  const size_t maxPartitionSize = getMaxOtaPartitionSize();
  if (maxPartitionSize > 0 && otaSize > maxPartitionSize) {
    LOG_ERR("OTA", "Firmware size %zu exceeds OTA partition %zu", otaSize, maxPartitionSize);
    lastError = "Update too large for OTA partition";
    return INTERNAL_UPDATE_ERROR;
  }

  // Fail closed: without a checksum we cannot tell a good image from a
  // corrupted or substituted one, and the post-write verify below has nothing
  // to compare against. Refuse here rather than after writing a partition we
  // intend to reject.
  if (selectedChecksum.isEmpty() && gpio.deviceIsX4()) {
    LOG_ERR("OTA", "Refusing unverified update: release metadata carries no checksum");
    lastError = "Update has no checksum";
    return UNVERIFIED_ERROR;
  }
  if (selectedChecksum.isEmpty()) {
    LOG_WRN("OTA", "Installing without a checksum (allowed: not X4)");
  }

  // Free the full release list except the chosen entry before starting TLS/OTA
  // so mbedTLS gets maximum contiguous heap.
  releases.clear();
  releases.shrink_to_fit();

  TimeSync::ensureTrustedClock();

  /* For better timing and connectivity, we disable power saving for WiFi */
  esp_wifi_set_ps(WIFI_PS_NONE);
  struct WifiPsRestore {
    ~WifiPsRestore() { esp_wifi_set_ps(WIFI_PS_MIN_MODEM); }
  } wifiPsRestore;

  OtaUpdaterError finalError = INTERNAL_UPDATE_ERROR;
  String finalMessage = "Update failed";

  for (uint8_t attempt = 1; attempt <= otaMaxAttempts; ++attempt) {
    if (otaCanceled(cancelRequested)) {
      lastError = "Update canceled";
      return INTERNAL_UPDATE_ERROR;
    }

    OtaTlsErrorState tlsState;
    esp_http_client_config_t client_config = {
        .url = otaUrl.c_str(),
        .timeout_ms = 15000,
        .event_handler = otaTlsEventHandler,
        /* Default HTTP client buffer size 512 byte only
         * not sufficient to handle URL redirection cases or
         * parsing of large HTTP headers.
         */
        .buffer_size = 8192,
        .buffer_size_tx = 8192,
        .user_data = &tlsState,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
    };

    esp_https_ota_config_t ota_config = {
        .http_config = &client_config,
        .http_client_init_cb = http_client_set_header_cb,
    };

    esp_https_ota_handle_t ota_handle = nullptr;
    const esp_partition_t* updatePartition = esp_ota_get_next_update_partition(nullptr);
    bool attemptFailed = false;
    bool attemptRetryable = false;
    OtaUpdaterError attemptError = INTERNAL_UPDATE_ERROR;
    String attemptMessage;

    auto abortOta = [&]() {
      if (ota_handle != nullptr) {
        const esp_err_t abortErr = esp_https_ota_abort(ota_handle);
        if (abortErr != ESP_OK) {
          LOG_WRN("OTA", "esp_https_ota_abort failed: %s", esp_err_to_name(abortErr));
        }
        ota_handle = nullptr;
      }
    };

    auto canRetry = [&]() {
      return attempt < otaMaxAttempts && WiFi.status() == WL_CONNECTED && !otaCanceled(cancelRequested);
    };

    processedSize = 0;
    esp_err_t esp_err = esp_https_ota_begin(&ota_config, &ota_handle);
    if (esp_err != ESP_OK) {
      const int mbedAbs = tlsState.mbedtlsErr < 0 ? -tlsState.mbedtlsErr : tlsState.mbedtlsErr;
      const char* mbedSign = tlsState.mbedtlsErr < 0 ? "-" : "";
      LOG_ERR("OTA",
              "HTTP OTA Begin failed (attempt %u/%u): %s (free=%u, largest=%u, tls=0x%x, mbedtls=%s0x%x, cert=0x%x)",
              static_cast<unsigned int>(attempt), static_cast<unsigned int>(otaMaxAttempts), esp_err_to_name(esp_err),
              static_cast<unsigned int>(ESP.getFreeHeap()), static_cast<unsigned int>(ESP.getMaxAllocHeap()),
              static_cast<unsigned int>(tlsState.espTlsErr), mbedSign, static_cast<unsigned int>(mbedAbs),
              static_cast<unsigned int>(tlsState.certFlags));
      attemptFailed = true;
      attemptError =
          (esp_err == ESP_ERR_NO_MEM || http_fetch::isTlsAllocationFailure(tlsState.espTlsErr, tlsState.mbedtlsErr))
              ? OOM_ERROR
              : HTTP_ERROR;
      attemptMessage =
          attemptError == OOM_ERROR ? "Not enough free memory to start OTA" : "Failed to start OTA session";
      attemptRetryable = canRetry() && attemptError != OOM_ERROR;
    }

    if (!attemptFailed) {
      const int discoveredImageSize = esp_https_ota_get_image_size(ota_handle);
      if (discoveredImageSize > 0) {
        totalSize = static_cast<size_t>(discoveredImageSize);
        if (maxPartitionSize > 0 && totalSize > maxPartitionSize) {
          LOG_ERR("OTA", "Discovered image size %zu exceeds OTA partition %zu", totalSize, maxPartitionSize);
          attemptFailed = true;
          attemptError = INTERNAL_UPDATE_ERROR;
          attemptMessage = "Update too large for OTA partition";
          attemptRetryable = false;
          abortOta();
        }
      }
    }

    if (!attemptFailed) {
      size_t lastProgressBytes = 0;
      unsigned long lastProgressAt = millis();

      do {
        if (otaCanceled(cancelRequested)) {
          attemptFailed = true;
          attemptError = INTERNAL_UPDATE_ERROR;
          attemptMessage = "Update canceled";
          attemptRetryable = false;
          abortOta();
          break;
        }

        if (WiFi.status() != WL_CONNECTED) {
          LOG_ERR("OTA", "WiFi disconnected during OTA");
          attemptFailed = true;
          attemptError = HTTP_ERROR;
          attemptMessage = "WiFi disconnected during update";
          attemptRetryable = false;
          abortOta();
          break;
        }

        esp_err = esp_https_ota_perform(ota_handle);
        const int imageLenRead = esp_https_ota_get_image_len_read(ota_handle);
        if (imageLenRead >= 0) {
          processedSize = static_cast<size_t>(imageLenRead);
        }
        const int discoveredImageSize = esp_https_ota_get_image_size(ota_handle);
        if (discoveredImageSize > 0) {
          totalSize = static_cast<size_t>(discoveredImageSize);
        }
        if (processedSize > lastProgressBytes) {
          lastProgressBytes = processedSize;
          lastProgressAt = millis();
        } else if (esp_err == ESP_ERR_HTTPS_OTA_IN_PROGRESS && (millis() - lastProgressAt) > otaNoProgressTimeoutMs) {
          LOG_ERR("OTA", "OTA stalled for >%lu ms without progress",
                  static_cast<unsigned long>(otaNoProgressTimeoutMs));
          attemptFailed = true;
          attemptError = HTTP_ERROR;
          attemptMessage = "Update stalled; check network and retry";
          attemptRetryable = canRetry();
          abortOta();
          break;
        }

        /* Signal for OtaUpdateActivity */
        render = true;
        vTaskDelay(10 / portTICK_PERIOD_MS);
      } while (esp_err == ESP_ERR_HTTPS_OTA_IN_PROGRESS);
    }

    if (!attemptFailed && esp_err != ESP_OK) {
      LOG_ERR("OTA", "esp_https_ota_perform failed (attempt %u/%u): %s", static_cast<unsigned int>(attempt),
              static_cast<unsigned int>(otaMaxAttempts), esp_err_to_name(esp_err));
      attemptFailed = true;
      attemptError = HTTP_ERROR;
      attemptMessage = "Update download failed";
      attemptRetryable = canRetry();
      abortOta();
    }

    if (!attemptFailed && !esp_https_ota_is_complete_data_received(ota_handle)) {
      LOG_ERR("OTA", "OTA image incomplete on attempt %u/%u", static_cast<unsigned int>(attempt),
              static_cast<unsigned int>(otaMaxAttempts));
      attemptFailed = true;
      attemptError = INTERNAL_UPDATE_ERROR;
      attemptMessage = "Incomplete update data received";
      attemptRetryable = canRetry();
      abortOta();
    }

    if (!attemptFailed) {
      esp_err = esp_https_ota_finish(ota_handle);
      ota_handle = nullptr;
      if (esp_err != ESP_OK) {
        LOG_ERR("OTA", "esp_https_ota_finish failed: %s", esp_err_to_name(esp_err));
        attemptFailed = true;
        attemptError = INTERNAL_UPDATE_ERROR;
        attemptMessage = "Failed to finalize update";
        attemptRetryable = false;
      }
    }

    // esp_https_ota_finish may already have pointed the bootloader at the new
    // slot, so any rejection from here on has to put it back.
    auto revertBootPartition = [](const char* why) {
      const esp_partition_t* runningPartition = esp_ota_get_running_partition();
      if (runningPartition == nullptr) {
        return;
      }
      const esp_err_t revertErr = esp_ota_set_boot_partition(runningPartition);
      if (revertErr != ESP_OK) {
        LOG_ERR("OTA", "Failed to restore running boot partition after %s: %s", why, esp_err_to_name(revertErr));
      }
    };

    // Reject a wrong-MCU image before it can become the boot target. We use
    // esp_https_ota, which writes the stream itself, so the header is read back
    // out of the partition rather than sniffed in flight.
    if (!attemptFailed && updatePartition != nullptr) {
      uint8_t header[14] = {};
      if (esp_partition_read(updatePartition, 0, header, sizeof(header)) != ESP_OK) {
        LOG_WRN("OTA", "Could not read back image header for chip check");
      } else if (firmware_flash::checkImageChipId(header) != firmware_flash::Result::OK) {
        attemptFailed = true;
        attemptError = WRONG_DEVICE_ERROR;
        attemptMessage = "Firmware is for a different device";
        attemptRetryable = false;  // retrying downloads the same wrong image
        revertBootPartition("chip mismatch");
      }
    }

    if (!attemptFailed && !selectedChecksum.isEmpty()) {
      size_t imageSize = processedSize;
      if (imageSize == 0) {
        imageSize = totalSize;
      }
      if (imageSize == 0) {
        imageSize = otaSize;
      }
      String checksumError;
      if (updatePartition == nullptr || imageSize == 0 ||
          !verifyPartitionChecksum(updatePartition, selectedChecksum, imageSize, checksumError)) {
        attemptFailed = true;
        attemptError = INTERNAL_UPDATE_ERROR;
        attemptMessage = checksumError.length() > 0 ? checksumError : "Checksum verification failed";
        attemptRetryable = false;
        revertBootPartition("checksum failure");
      }
    }

    if (!attemptFailed) {
      LOG_INF("OTA", "Update completed");

      if (!selectedBundleId.isEmpty()) {
        strncpy(SETTINGS.installedOtaBundle, selectedBundleId.c_str(), sizeof(SETTINGS.installedOtaBundle) - 1);
        SETTINGS.installedOtaBundle[sizeof(SETTINGS.installedOtaBundle) - 1] = '\0';
        const bool saved = SETTINGS.saveToFile();
        if (!saved) {
          LOG_WRN("OTA", "Failed to persist installed release metadata to SD card");
        }
      }

      return OK;
    }

    finalError = attemptError;
    finalMessage = attemptMessage;
    lastError = attemptMessage;

    if (!attemptRetryable) {
      return attemptError;
    }

    const uint32_t backoffMs = otaRetryBackoffBaseMs << (attempt - 1);
    LOG_WRN("OTA", "Retrying OTA in %lu ms (next attempt %u/%u): %s", static_cast<unsigned long>(backoffMs),
            static_cast<unsigned int>(attempt + 1), static_cast<unsigned int>(otaMaxAttempts), attemptMessage.c_str());
    vTaskDelay(backoffMs / portTICK_PERIOD_MS);
  }

  if (lastError.isEmpty()) {
    lastError = otaCanceled(cancelRequested) ? "Update canceled" : finalMessage;
  }
  if (otaCanceled(cancelRequested)) {
    return INTERNAL_UPDATE_ERROR;
  }
  return finalError;
}
