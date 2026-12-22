#include "KOReaderAuthActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <InflateReader.h>
#include <Logging.h>
#include <WiFi.h>

#include "KOReaderCredentialStore.h"
#include "KOReaderSyncClient.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "core/registries/HeapReclaimRegistry.h"
#include "features/status_overlay/Layout.h"
#include "fontIds.h"
#include "network/KOReaderRecovery.h"
#include "network/background/BackgroundWebServer.h"
#include "network/background/BackgroundWifiService.h"
#include "util/TimeSync.h"

void KOReaderAuthActivity::onWifiSelectionComplete(const bool success) {
  if (!success) {
    {
      RenderLock lock(*this);
      state = FAILED;
      errorMessage = "WiFi connection failed";
    }
    requestUpdate();
    return;
  }

  // Modem sleep stalls the TLS handshake and can time authentication out.
  WiFi.setSleep(false);

  if (authTaskHandle != nullptr && !authTaskExited.load()) {
    LOG_WRN("KOAUTH", "Auth task already running, skipping second task creation");
    return;
  }

  {
    RenderLock lock(*this);
    state = AUTHENTICATING;
    statusMessage = "Authenticating...";
  }
  requestUpdate();

  authTaskExited.store(false);
  const BaseType_t created = xTaskCreate(
      [](void* param) {
        auto* self = static_cast<KOReaderAuthActivity*>(param);
        self->performAuthentication();
        self->authTaskExited.store(true);
        vTaskDelete(nullptr);
      },
      "AuthTask", BackgroundWifiService::taskStackBytes(), this, 1, &authTaskHandle);
  if (created != pdPASS) {
    authTaskHandle = nullptr;
    authTaskExited.store(true);
    LOG_ERR("KOAUTH", "Failed to create auth task (heap: %u)", static_cast<unsigned int>(ESP.getFreeHeap()));
    {
      RenderLock lock(*this);
      state = FAILED;
      errorMessage = KOReaderSyncClient::errorString(KOReaderSyncClient::LOW_MEMORY);
    }
    requestUpdate();
  }
}

void KOReaderAuthActivity::performAuthentication() {
  TimeSync::ensureTrustedClock();
  const auto result = KOReaderSyncClient::authenticate();

  {
    RenderLock lock(*this);
    if (result == KOReaderSyncClient::OK) {
      state = SUCCESS;
      statusMessage = "Successfully authenticated!";
    } else if (result == KOReaderSyncClient::LOW_MEMORY && KOReaderRecovery::shouldRecover(resumedFromRecovery, true)) {
      pendingLowMemoryRecovery.store(true);
      state = FAILED;
      errorMessage = KOReaderSyncClient::errorString(result);
    } else {
      state = FAILED;
      errorMessage = KOReaderSyncClient::errorString(result);
    }
  }
  requestUpdate();
}

void KOReaderAuthActivity::onEnter() {
  Activity::onEnter();
  // cppcheck-suppress knownConditionTrueFalse
  if (!core::HeapReclaimRegistry::empty()) {
    core::HeapReclaimRegistry::releaseAll();
  }
  if (auto* fcm = renderer.getFontCacheManager()) {
    fcm->clearCache();
  }
  InflateReader::releaseSharedWindow();

  // Release both background listeners on the activity thread before starting TLS.
  if (BG_WIFI.isPendingOrRunning()) BG_WIFI.stop(/*keepWifi=*/true);
  BackgroundWebServer::getInstance().stop(/*keepWifi=*/true);

  // Turn on WiFi
  WiFi.mode(WIFI_STA);

  // Check if already connected
  if (WiFi.status() == WL_CONNECTED) {
    state = AUTHENTICATING;
    statusMessage = "Authenticating...";
    requestUpdate();

    // Perform authentication in a separate task. Uses the shared 8 KB stack
    // size: 4 KB overflowed mid-TLS handshake on device (see koreader_sync/Registration.cpp).
    authTaskExited.store(false);
    const BaseType_t created = xTaskCreate(
        [](void* param) {
          auto* self = static_cast<KOReaderAuthActivity*>(param);
          self->performAuthentication();
          // Signal completion before self-deleting so onExit() can free the
          // activity without a use-after-free.
          self->authTaskExited.store(true);
          vTaskDelete(nullptr);
        },
        "AuthTask", BackgroundWifiService::taskStackBytes(), this, 1, &authTaskHandle);
    if (created != pdPASS) {
      authTaskHandle = nullptr;
      authTaskExited.store(true);
      LOG_ERR("KOAUTH", "Failed to create auth task (heap: %u)", static_cast<unsigned int>(ESP.getFreeHeap()));
      {
        RenderLock lock(*this);
        state = FAILED;
        errorMessage = KOReaderSyncClient::errorString(KOReaderSyncClient::LOW_MEMORY);
      }
      requestUpdate();
    }
    return;
  }

  // Launch WiFi selection
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void KOReaderAuthActivity::onExit() {
  Activity::onExit();

  // Wait for the background auth task to finish before destroying this
  // heap-allocated activity (and before any restart below).
  if (authTaskHandle) {
    constexpr int timeoutMs = 10000;
    constexpr int pollMs = 20;
    for (int waited = 0; !authTaskExited.load() && waited < timeoutMs; waited += pollMs) {
      vTaskDelay(pdMS_TO_TICKS(pollMs));
    }
    while (!authTaskExited.load()) {
      vTaskDelay(pdMS_TO_TICKS(50));
    }
    authTaskHandle = nullptr;
  }

  recoverHeapAfterWifi("KOAUTH");
}

void KOReaderAuthActivity::render(RenderLock&&) {
  renderer.clearScreen();
  renderer.drawCenteredText(UI_12_FONT_ID, 15 + features::status_overlay::topInset(), tr(STR_KOREADER_AUTH), true,
                            EpdFontFamily::BOLD);

  if (state == AUTHENTICATING) {
    renderer.drawCenteredText(UI_10_FONT_ID, 300, statusMessage.c_str(), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  if (state == SUCCESS) {
    renderer.drawCenteredText(UI_10_FONT_ID, 280, "Success!", true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, 320, tr(STR_SYNC_READY));

    const auto labels = mappedInput.mapLabels("Done", "", "", "");
    renderer.drawButtonHints(UI_10_FONT_ID, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }

  if (state == FAILED) {
    renderer.drawCenteredText(UI_10_FONT_ID, 280, tr(STR_AUTH_FAILED), true, EpdFontFamily::BOLD);
    const int height = renderer.getLineHeight(UI_10_FONT_ID);
    const int messageWidth = renderer.getScreenWidth() - 40;
    const auto errorLines = renderer.wrappedText(UI_10_FONT_ID, errorMessage.c_str(), messageWidth, 3);
    int messageY = 320;
    for (const auto& line : errorLines) {
      renderer.drawCenteredText(UI_10_FONT_ID, messageY, line.c_str());
      messageY += height + 4;
    }

    const auto labels = mappedInput.mapLabels("Back", "", "", "");
    renderer.drawButtonHints(UI_10_FONT_ID, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer();
    return;
  }
}

void KOReaderAuthActivity::loop() {
  if (pendingLowMemoryRecovery.exchange(false)) {
    const uint8_t profileIndex = static_cast<uint8_t>(KOREADER_STORE.getActiveProfileIndex());
    const uint32_t identity =
        KOReaderRecovery::profileIdentity(KOREADER_STORE.getUsername(), KOREADER_STORE.getBaseUrl());
    LOG_WRN("KOAUTH", "Low heap during auth preflight; rebooting once to recover clean heap");
    silentRestartToKOReaderAuth(profileIndex, identity);
    return;
  }
  if (state == SUCCESS || state == FAILED) {
    if (mappedInput.wasPressed(MappedInputManager::Button::Back) ||
        mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      finish();
    }
  }
}
