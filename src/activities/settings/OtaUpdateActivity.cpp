#include "OtaUpdateActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <InflateReader.h>
#include <Logging.h>
#include <WiFi.h>

#include <cstdio>
#include <string>

#include "MappedInputManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "core/registries/HeapReclaimRegistry.h"
#include "fontIds.h"
#include "network/ota/OtaReleaseOrder.h"
#include "network/ota/OtaUpdater.h"

namespace {
constexpr uint32_t kOtaWorkerStackBytes = 16384;

void reclaimHeapForOta(GfxRenderer& renderer, const char* stage) {
  // cppcheck-suppress knownConditionTrueFalse
  if (!core::HeapReclaimRegistry::empty()) {
    core::HeapReclaimRegistry::releaseAll();
  }
  if (auto* fcm = renderer.getFontCacheManager()) {
    fcm->clearCache();
  }
  InflateReader::releaseSharedWindow();
  LOG_DBG("OTA", "Reclaimed caches (%s): free=%u maxAlloc=%u", stage, static_cast<unsigned>(ESP.getFreeHeap()),
          static_cast<unsigned>(ESP.getMaxAllocHeap()));
}

std::string formatOtaByteCount(const size_t bytes) {
  char buf[32];
  if (bytes >= 1024u * 1024u) {
    const unsigned long tenths =
        static_cast<unsigned long>((static_cast<uint64_t>(bytes) * 10u + (512u * 1024u)) / (1024u * 1024u));
    snprintf(buf, sizeof(buf), "%lu.%lu MB", tenths / 10u, tenths % 10u);
    return buf;
  }
  if (bytes >= 1024u) {
    snprintf(buf, sizeof(buf), "%lu KB", static_cast<unsigned long>(bytes / 1024u));
    return buf;
  }
  snprintf(buf, sizeof(buf), "%lu B", static_cast<unsigned long>(bytes));
  return buf;
}

const char* variantLabel(const ReleaseVariant variant) {
  switch (variant) {
    case ReleaseVariant::Standard:
      return tr(STR_OTA_VARIANT_STANDARD);
    case ReleaseVariant::Full:
      return tr(STR_OTA_VARIANT_FULL);
    case ReleaseVariant::Lean:
      return tr(STR_OTA_VARIANT_LEAN);
  }
  return tr(STR_OTA_VARIANT_STANDARD);
}

const char* translateFetchReason(const http_fetch::Reason reason, const int httpStatus) {
  if (httpStatus == 403 || httpStatus == 429) {
    return tr(STR_OTA_ERR_RATE_LIMITED);
  }
  switch (reason) {
    case http_fetch::Reason::LowMemory:
    case http_fetch::Reason::AllocationFailure:
      return tr(STR_OTA_ERR_LOW_MEMORY);
    case http_fetch::Reason::Connect:
      return tr(STR_OTA_ERR_CONNECTION);
    case http_fetch::Reason::TlsHandshake:
      return tr(STR_OTA_ERR_TLS);
    case http_fetch::Reason::IncompleteBody:
      return tr(STR_OTA_ERR_INCOMPLETE);
    case http_fetch::Reason::InvalidXml:
      return tr(STR_OTA_ERR_BAD_RESPONSE);
    case http_fetch::Reason::Authentication:
    case http_fetch::Reason::HttpStatus:
      return tr(STR_OTA_ERR_HTTP);
    case http_fetch::Reason::Ok:
    case http_fetch::Reason::Aborted:
    case http_fetch::Reason::Unknown:
      return tr(STR_UPDATE_FAILED);
  }
  return tr(STR_UPDATE_FAILED);
}

const char* translateInstallError(const OtaUpdater::OtaUpdaterError err) {
  switch (err) {
    case OtaUpdater::WRONG_DEVICE_ERROR:
      return tr(STR_FIRMWARE_WRONG_DEVICE);
    case OtaUpdater::UNVERIFIED_ERROR:
      return tr(STR_FIRMWARE_UNVERIFIED);
    case OtaUpdater::OOM_ERROR:
      return tr(STR_OTA_ERR_LOW_MEMORY);
    case OtaUpdater::HTTP_ERROR:
      return tr(STR_OTA_ERR_DOWNLOAD);
    default:
      return tr(STR_UPDATE_FAILED);
  }
}
}  // namespace

void OtaUpdateActivity::otaWorkerTrampoline(void* param) {
  auto* self = static_cast<OtaUpdateActivity*>(param);
  self->otaWorkerLoop();
}

void OtaUpdateActivity::dispatchWorker(const OtaWorkerCmd cmd) {
  workerCmd.store(cmd);
  if (otaWorkerTaskHandle) {
    xTaskNotify(otaWorkerTaskHandle, 1, eIncrement);
  }
}

bool OtaUpdateActivity::ensureWorkerTask() {
  if (otaWorkerTaskHandle != nullptr) {
    return true;
  }
  workerExitRequested.store(false);
  workerHasExited.store(false);
  workerCmd.store(OtaWorkerCmd::NONE);
  if (xTaskCreate(&OtaUpdateActivity::otaWorkerTrampoline, "OtaWorkerTask", kOtaWorkerStackBytes, this, 1,
                  &otaWorkerTaskHandle) != pdPASS) {
    LOG_ERR("OTA", "Failed to create OTA worker task (free=%u, largest=%u)", static_cast<unsigned>(ESP.getFreeHeap()),
            static_cast<unsigned>(ESP.getMaxAllocHeap()));
    otaWorkerTaskHandle = nullptr;
    return false;
  }
  return true;
}

void OtaUpdateActivity::startLoadReleases(const char* reclaimStage) {
  reclaimHeapForOta(renderer, reclaimStage);

  if (!ensureWorkerTask()) {
    {
      RenderLock lock(*this);
      failedDuringInstall = false;
      failedDetail = tr(STR_OTA_ERR_LOW_MEMORY);
      state = FAILED;
    }
    requestUpdate(true);
    return;
  }

  {
    RenderLock lock(*this);
    failedDuringInstall = false;
    failedDetail = nullptr;
    state = CHECKING_RELEASES;
  }
  requestUpdate(true);
  dispatchWorker(OtaWorkerCmd::LOAD_RELEASES);
}

void OtaUpdateActivity::startInstallUpdate(const char* reclaimStage) {
  {
    RenderLock lock(*this);
    displayReleases.clear();
    displayReleases.shrink_to_fit();
    selectedReleaseIndex = 0;
    failedDuringInstall = false;
    failedDetail = nullptr;
    state = UPDATE_IN_PROGRESS;
  }
  restartAtMs = 0;
  lastUpdaterPercentage = UNINITIALIZED_PERCENTAGE;
  requestUpdate(true);

  reclaimHeapForOta(renderer, reclaimStage);

  if (!ensureWorkerTask()) {
    {
      RenderLock lock(*this);
      failedDuringInstall = true;
      failedDetail = tr(STR_OTA_ERR_LOW_MEMORY);
      state = FAILED;
    }
    requestUpdate(true);
    return;
  }

  dispatchWorker(OtaWorkerCmd::INSTALL_UPDATE);
}

bool OtaUpdateActivity::waitForRenderLockOrExit() {
  // Yield while RenderLock is held so onExit() (which holds RenderLock) cannot deadlock waiting for the worker.
  while (RenderLock::peek()) {
    if (workerExitRequested.load()) {
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return !workerExitRequested.load();
}

void OtaUpdateActivity::otaWorkerLoop() {
  while (!workerExitRequested.load()) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (workerExitRequested.load()) break;

    const auto cmd = workerCmd.exchange(OtaWorkerCmd::NONE);

    if (cmd == OtaWorkerCmd::LOAD_RELEASES) {
      const http_fetch::Reason reason = updater.loadReleases();
      if (workerExitRequested.load()) break;

      if (reason == http_fetch::Reason::Ok) {
        std::vector<OtaUpdater::ReleaseEntry> fetched = updater.getReleases();
        const bool truncated = updater.areReleasesTruncated();
        if (!waitForRenderLockOrExit()) break;
        {
          RenderLock lock(*this);
          displayReleases.swap(fetched);
          displayTruncated = truncated;
          selectedReleaseIndex = 0;
          failedDuringInstall = false;
          failedDetail = nullptr;
          state = displayReleases.empty() ? EMPTY_LIST : SELECTING_RELEASE;
        }
      } else {
        const int status = updater.getLastHttpStatus();
        LOG_ERR("OTA", "Release list load failed: reason=%s status=%d", http_fetch::reasonName(reason), status);
        if (!waitForRenderLockOrExit()) break;
        {
          RenderLock lock(*this);
          displayReleases.clear();
          displayTruncated = false;
          failedDuringInstall = false;
          failedDetail = translateFetchReason(reason, status);
          state = FAILED;
        }
      }
      requestUpdate(true);
    }

    if (cmd == OtaWorkerCmd::INSTALL_UPDATE) {
      const auto res = updater.installUpdate();
      if (workerExitRequested.load()) break;

      if (!waitForRenderLockOrExit()) break;
      {
        RenderLock lock(*this);
        if (res != OtaUpdater::OK) {
          LOG_ERR("OTA", "Update install failed: %d (%s)", res, updater.getLastError().c_str());
          failedDuringInstall = true;
          failedDetail = translateInstallError(res);
          state = FAILED;
        } else {
          state = FINISHED;
        }
      }
      requestUpdate(true);
    }
  }

  workerHasExited.store(true);
  vTaskDelete(nullptr);
}

void OtaUpdateActivity::onWifiSelectionComplete(const bool success) {
  if (!success) {
    LOG_ERR("OTA", "WiFi connection failed, exiting");
    finish();
    return;
  }

  LOG_INF("OTA", "WiFi connected, loading OTA releases");
  startLoadReleases("pre-releases");
}

void OtaUpdateActivity::onEnter() {
  Activity::onEnter();

  reclaimHeapForOta(renderer, "enter");

  workerExitRequested.store(false);
  workerHasExited.store(false);
  workerCmd.store(OtaWorkerCmd::NONE);
  otaWorkerTaskHandle = nullptr;
  updater.setCancelFlag(&workerExitRequested);

  // Turn on WiFi immediately; defer creating the 16 KB worker task until after
  // Wi-Fi selection succeeds so scanning/association doesn't compete with it.
  LOG_INF("OTA", "Turning on WiFi...");
  WiFi.mode(WIFI_STA);

  LOG_DBG("OTA", "Launching WifiSelectionActivity...");
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void OtaUpdateActivity::onExit() {
  Activity::onExit();

  // Note: onExit() runs with RenderLock already held by ActivityManager.
  // Never acquire RenderLock here. Signal exit first so any in-flight worker
  // exits cooperatively instead of blocking on RenderLock.
  workerExitRequested.store(true);

  WiFi.disconnect(false);
  delay(100);
  WiFi.mode(WIFI_OFF);
  delay(100);

  if (otaWorkerTaskHandle) {
    xTaskNotify(otaWorkerTaskHandle, 1, eIncrement);
    constexpr int workerExitTimeoutMs = 45000;
    constexpr int pollMs = 20;
    for (int waited = 0; !workerHasExited.load() && waited < workerExitTimeoutMs; waited += pollMs) {
      vTaskDelay(pdMS_TO_TICKS(pollMs));
    }
    if (!workerHasExited.load()) {
      LOG_WRN("OTA", "Worker still shutting down after %d ms; waiting for cooperative exit", workerExitTimeoutMs);
      while (!workerHasExited.load()) {
        vTaskDelay(pdMS_TO_TICKS(100));
      }
    }
    otaWorkerTaskHandle = nullptr;
  }
}

void OtaUpdateActivity::render(RenderLock&&) {
  float updaterProgress = 0;
  if (state == UPDATE_IN_PROGRESS) {
    const size_t processed = updater.getProcessedSize();
    const size_t total = updater.getTotalSize();
    LOG_DBG("OTA", "Update progress: %u / %u", static_cast<unsigned>(processed), static_cast<unsigned>(total));
    updaterProgress = (total > 0) ? static_cast<float>(processed) / static_cast<float>(total) : 0.0f;
    // Only update every 2% at the most
    if (total > 0 && static_cast<int>(updaterProgress * 50) == static_cast<int>(lastUpdaterPercentage / 2)) {
      return;
    }
    lastUpdaterPercentage = static_cast<unsigned int>(updaterProgress * 100);
  }

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const int contentTop = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int contentHeight = pageHeight - contentTop - metrics.buttonHintsHeight - metrics.verticalSpacing * 2;

  renderer.clearScreen();

  if (state == CHECKING_RELEASES) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_UPDATE));
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_CHECKING_UPDATE), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  if (state == SELECTING_RELEASE) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_UPDATE),
                   displayTruncated ? tr(STR_OTA_LIST_TRUNCATED) : nullptr);

    const int itemCount = static_cast<int>(displayReleases.size());
    const int safeIndex =
        (itemCount > 0 && selectedReleaseIndex >= 0 && selectedReleaseIndex < itemCount) ? selectedReleaseIndex : 0;

    GUI.drawList(
        renderer, Rect{0, contentTop, pageWidth, contentHeight}, itemCount, safeIndex,
        [this](const int index) -> std::string {
          const auto& entry = displayReleases[static_cast<size_t>(index)];
          return entry.version + " · " + variantLabel(entry.variant);
        },
        [this](const int index) -> std::string {
          const auto& entry = displayReleases[static_cast<size_t>(index)];
          std::string sub = entry.tagName;
          const std::string date = ota_release::formatIsoDate(entry.updatedAt);
          if (!date.empty()) {
            sub += " · ";
            sub += date;
          }
          if (entry.size > 0) {
            sub += " · ";
            sub += formatOtaByteCount(entry.size);
          }
          if (!entry.installable) {
            sub += " · ";
            sub += tr(STR_OTA_TOO_LARGE);
          }
          return sub;
        },
        nullptr,
        [this](const int index) -> std::string {
          const auto& entry = displayReleases[static_cast<size_t>(index)];
          if (ota_release::isInstalledBuild(entry.version.c_str(), entry.variant, CROSSPOINT_VERSION)) {
            return tr(STR_OTA_INSTALLED);
          }
          return "";
        },
        false, [this](const int index) -> bool { return !displayReleases[static_cast<size_t>(index)].installable; });

    const bool canSelect = itemCount > 0 && displayReleases[static_cast<size_t>(safeIndex)].installable;
    const auto labels =
        mappedInput.mapLabels(tr(STR_BACK), canSelect ? tr(STR_SELECT) : "", tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  if (state == WAITING_CONFIRMATION) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_OTA_CONFIRM_TITLE));

    const int left = metrics.contentSidePadding;
    const int maxW = pageWidth - left * 2;
    const int lineStep = renderer.getLineHeight(UI_10_FONT_ID) + 10;
    int y = contentTop + metrics.verticalSpacing * 2;

    const std::string currentLine = std::string(tr(STR_OTA_CURRENT_VERSION)) + ": " + CROSSPOINT_VERSION;
    const std::string chosenLine = std::string(tr(STR_OTA_CHOSEN_VERSION)) + ": " + confirmedEntry.version;
    const std::string variantLine = std::string(tr(STR_OTA_VARIANT)) + ": " + variantLabel(confirmedEntry.variant) +
                                    " (" + confirmedEntry.tagName + ")";
    const std::string sizeLine = std::string(tr(STR_OTA_SIZE)) + ": " + formatOtaByteCount(confirmedEntry.size);

    renderer.drawText(UI_10_FONT_ID, left, y, renderer.truncatedText(UI_10_FONT_ID, currentLine.c_str(), maxW).c_str());
    y += lineStep;
    renderer.drawText(UI_10_FONT_ID, left, y,
                      renderer.truncatedText(UI_10_FONT_ID, chosenLine.c_str(), maxW, EpdFontFamily::BOLD).c_str(),
                      true, EpdFontFamily::BOLD);
    y += lineStep;
    renderer.drawText(UI_10_FONT_ID, left, y, renderer.truncatedText(UI_10_FONT_ID, variantLine.c_str(), maxW).c_str());
    y += lineStep;
    renderer.drawText(UI_10_FONT_ID, left, y, renderer.truncatedText(UI_10_FONT_ID, sizeLine.c_str(), maxW).c_str());
    y += lineStep + 12;

    const auto rel = ota_release::compareToInstalled(confirmedEntry.version.c_str(), CROSSPOINT_VERSION);
    if (rel == ota_release::VersionRelation::Older) {
      renderer.drawText(
          UI_10_FONT_ID, left, y,
          renderer.truncatedText(UI_10_FONT_ID, tr(STR_OTA_OLDER_WARNING), maxW, EpdFontFamily::BOLD).c_str(), true,
          EpdFontFamily::BOLD);
    } else if (ota_release::isInstalledBuild(confirmedEntry.version.c_str(), confirmedEntry.variant,
                                             CROSSPOINT_VERSION)) {
      renderer.drawText(UI_10_FONT_ID, left, y,
                        renderer.truncatedText(UI_10_FONT_ID, tr(STR_OTA_SAME_VERSION_NOTE), maxW).c_str());
    }

    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_INSTALL), "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  if (state == UPDATE_IN_PROGRESS) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_UPDATE));

    const int barX = metrics.contentSidePadding;
    const int barW = pageWidth - barX * 2;
    const int barH = 44;
    const int barY = contentTop + contentHeight / 2 - barH / 2;

    renderer.drawCenteredText(UI_10_FONT_ID, barY - 36, tr(STR_UPDATING), true, EpdFontFamily::BOLD);
    renderer.drawRect(barX, barY, barW, barH);
    if (updater.getTotalSize() > 0) {
      const int innerW = static_cast<int>(updaterProgress * static_cast<float>(barW - 8));
      if (innerW > 0) {
        renderer.fillRect(barX + 4, barY + 4, innerW, barH - 8);
      }
      const std::string pctText = std::to_string(static_cast<int>(updaterProgress * 100)) + "%";
      const std::string bytesText =
          formatOtaByteCount(updater.getProcessedSize()) + " / " + formatOtaByteCount(updater.getTotalSize());
      renderer.drawCenteredText(UI_10_FONT_ID, barY + barH + 18, pctText.c_str());
      renderer.drawCenteredText(UI_10_FONT_ID, barY + barH + 42, bytesText.c_str());
    } else {
      renderer.drawCenteredText(UI_10_FONT_ID, barY + barH + 18, tr(STR_DOWNLOADING), true, EpdFontFamily::BOLD);
      const std::string bytesText = formatOtaByteCount(updater.getProcessedSize());
      renderer.drawCenteredText(UI_10_FONT_ID, barY + barH + 42, bytesText.c_str());
    }
    renderer.displayBuffer();
    return;
  }

  if (state == EMPTY_LIST) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_UPDATE));
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2, tr(STR_OTA_NO_RELEASES), true, EpdFontFamily::BOLD);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_RETRY), "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  if (state == FAILED) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_UPDATE));
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - 20, tr(STR_UPDATE_FAILED), true, EpdFontFamily::BOLD);
    const char* detail = failedDetail != nullptr ? failedDetail : tr(STR_UPDATE_FAILED);
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 12, detail);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_RETRY), "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  if (state == FINISHED) {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_UPDATE));
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 - 20, tr(STR_UPDATE_COMPLETE), true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 20, tr(STR_BOOTING), true);
    renderer.displayBuffer();
    state = SHUTTING_DOWN;
    restartAtMs = millis() + 1500;
    return;
  }
}

void OtaUpdateActivity::loop() {
  if (updater.getRender()) {
    requestUpdate();
  }

  if (state == SELECTING_RELEASE) {
    const int itemCount = static_cast<int>(displayReleases.size());
    if (itemCount > 0) {
      buttonNavigator.onNext([this, itemCount] {
        selectedReleaseIndex = ButtonNavigator::nextIndex(selectedReleaseIndex, itemCount);
        requestUpdate();
      });

      buttonNavigator.onPrevious([this, itemCount] {
        selectedReleaseIndex = ButtonNavigator::previousIndex(selectedReleaseIndex, itemCount);
        requestUpdate();
      });

      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        const size_t idx = static_cast<size_t>(selectedReleaseIndex);
        if (idx < displayReleases.size() && displayReleases[idx].installable) {
          if (updater.selectRelease(idx)) {
            LOG_INF("OTA", "Selected release: %s (%s)", displayReleases[idx].version.c_str(),
                    displayReleases[idx].assetName.c_str());
            {
              RenderLock lock(*this);
              confirmedEntry = displayReleases[idx];
              state = WAITING_CONFIRMATION;
            }
            requestUpdate(true);
          } else {
            {
              RenderLock lock(*this);
              failedDuringInstall = false;
              failedDetail = tr(STR_OTA_TOO_LARGE);
              state = FAILED;
            }
            requestUpdate(true);
          }
        }
      }
    }

    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      workerExitRequested.store(true);
      finish();
    }

    return;
  }

  if (state == WAITING_CONFIRMATION) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      LOG_INF("OTA", "User confirmed update, dispatching install to worker");
      startInstallUpdate("pre-install");
    }

    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      {
        RenderLock lock(*this);
        state = SELECTING_RELEASE;
      }
      requestUpdate(true);
    }

    return;
  }

  if (state == EMPTY_LIST) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      startLoadReleases("retry-releases");
    }

    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      workerExitRequested.store(true);
      finish();
    }

    return;
  }

  if (state == FAILED) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      if (failedDuringInstall && updater.hasSelectedRelease()) {
        startInstallUpdate("retry-install");
      } else {
        startLoadReleases("retry-releases");
      }
    }

    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      workerExitRequested.store(true);
      finish();
    }

    return;
  }

  if (state == SHUTTING_DOWN) {
    if (restartAtMs != 0 && millis() >= restartAtMs) {
      ESP.restart();
    }
  }
}
