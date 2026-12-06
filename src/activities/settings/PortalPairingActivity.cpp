#include "PortalPairingActivity.h"

#include <ArduinoJson.h>
#include <I18n.h>
#include <WiFi.h>

#include <algorithm>
#include <cstring>

#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/QrUtils.h"

namespace {
bool reached(uint32_t now, uint32_t target) { return static_cast<int32_t>(now - target) >= 0; }

bool validUserCode(const std::string& code) {
  constexpr char alphabet[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
  if (code.size() != 9 || code[4] != '-') return false;
  for (size_t i = 0; i < code.size(); ++i) {
    if (i != 4 && (code[i] == 0 || !std::strchr(alphabet, code[i]))) return false;
  }
  return true;
}
}  // namespace

void PortalPairingActivity::onEnter() {
  Activity::onEnter();
  base = portal::loadBaseUrl();
  if (base.empty()) {
    editUrl();
  } else {
    connectWifi();
  }
}

void PortalPairingActivity::onExit() {
  // The HTTP client owns buffers used by the worker until it returns.
  while (!workerDone.load()) vTaskDelay(pdMS_TO_TICKS(20));
  Activity::onExit();
}

void PortalPairingActivity::editUrl() {
  deviceCode.clear();
  {
    RenderLock lock(*this);
    state = State::Connecting;
  }
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_PORTAL_URL),
                                                                 base.empty() ? "https://" : base,
                                                                 core::kProvisioningUrlLimit - 32, InputType::Url),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) {
                             finish();
                             return;
                           }
                           const auto& text = std::get<KeyboardResult>(result.data).text;
                           if (!portal::isBaseUrl(text)) {
                             fail(tr(STR_PORTAL_INVALID_URL));
                           } else if (!portal::saveBaseUrl(text)) {
                             fail(tr(STR_ERROR_GENERAL_FAILURE));
                           } else {
                             base = core::trimProvisioningUrl(text);
                             connectWifi();
                           }
                         });
}

void PortalPairingActivity::connectWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    startPairing();
    return;
  }
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled || WiFi.status() != WL_CONNECTED) {
                             fail(tr(STR_WIFI_CONN_FAILED));
                           } else {
                             startPairing();
                           }
                         });
}

void PortalPairingActivity::startPairing() {
  {
    RenderLock lock(*this);
    state = State::Connecting;
  }
  requestUpdate();
  launchRequest(Operation::Start);
}

void PortalPairingActivity::launchRequest(Operation op) {
  operation = op;
  workerDone.store(false);
  if (xTaskCreate(
          [](void* param) {
            auto* self = static_cast<PortalPairingActivity*>(param);
            const bool start = self->operation == Operation::Start;
            const char* action = start ? "/start" : "/poll";
            const std::string field = start ? "" : "device_code";
            self->reply = portal::post(self->base + "/api/madeinalab-device" + action, field, self->deviceCode);
            if (self->reply.status == 404) {
              self->reply = portal::post(self->base + "/api/forkdrift-device" + action, field, self->deviceCode);
            }
            self->workerDone.store(true);
            vTaskDelete(nullptr);
          },
          "PortalPairing", 6144, this, 1, nullptr) != pdPASS) {
    workerDone.store(true);
    operation = Operation::None;
    fail(tr(STR_ERROR_GENERAL_FAILURE));
  }
}

void PortalPairingActivity::fail(const char* reason) {
  {
    RenderLock lock(*this);
    state = State::Failed;
    message = reason;
  }
  deviceCode.clear();
  requestUpdate();
}

void PortalPairingActivity::finishRequest() {
  const auto op = operation;
  operation = Operation::None;
  auto response = std::move(reply);
  reply = {};
  const uint32_t now = millis();
  if (response.status == 410) {
    fail(tr(STR_PORTAL_PAIR_EXPIRED));
    return;
  }
  if (op == Operation::Poll && response.status == 429) {
    periodMs = std::max(std::min<uint32_t>(60000, periodMs + 5000), response.retryAfter * 1000);
    pollAt = now + periodMs;
    return;
  }
  if (op == Operation::Poll && response.status == 202 && !response.error) {
    pollAt = now + periodMs;
    return;
  }
  if (response.error || response.status != 200) {
    fail(tr(STR_CONNECTION_FAILED));
    return;
  }
  if (op == Operation::Start) {
    JsonDocument doc;
    if (deserializeJson(doc, response.body, DeserializationOption::NestingLimit(3))) {
      fail(tr(STR_PORTAL_INVALID_RESPONSE));
      return;
    }
    deviceCode = doc["device_code"] | std::string{};
    auto shortCode = doc["user_code"] | std::string{};
    auto uri = doc["verification_uri"] | std::string{};
    auto completeUri = doc["verification_uri_complete"] | std::string{};
    const int interval = doc["interval"] | 5;
    const int expires = doc["expires_in"] | 0;
    if (deviceCode.empty() || deviceCode.size() > 256 || !validUserCode(shortCode) ||
        !core::isProvisioningHttpsUrl(uri) || !core::isProvisioningHttpsUrl(completeUri) || interval < 1 ||
        interval > 60 || expires < 1 || expires > 900) {
      fail(tr(STR_PORTAL_INVALID_RESPONSE));
      return;
    }
    periodMs = static_cast<uint32_t>(interval) * 1000;
    pollAt = now + periodMs;
    expiresAt = now + static_cast<uint32_t>(expires) * 1000;
    {
      RenderLock lock(*this);
      userCode = std::move(shortCode);
      verificationUri = std::move(uri);
      qrUri = std::move(completeUri);
      state = State::Waiting;
    }
    requestUpdate();
    return;
  }
  deviceCode.clear();
  const auto config = core::parseStackProvisioning(response.body);
  if (!config) {
    fail(tr(STR_PORTAL_INVALID_RESPONSE));
    return;
  }
  std::string().swap(response.body);
  {
    RenderLock lock(*this);
    state = State::Verifying;
  }
  requestUpdateAndWait();
  const auto checks = portal::applyAndVerify(*config);
  {
    RenderLock lock(*this);
    stackName = config->opds.name;
    hasSync = config->kosync.has_value();
    verification = checks;
    state = State::Done;
  }
  requestUpdate();
}

void PortalPairingActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      (state == State::Done && mappedInput.wasReleased(MappedInputManager::Button::Confirm))) {
    cancelling = true;
  }
  if (cancelling) {
    if (workerDone.load()) finish();
    return;
  }
  if (operation != Operation::None) {
    if (workerDone.load()) finishRequest();
    return;
  }
  if (state == State::Waiting || state == State::Failed) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      editUrl();
      return;
    }
  }
  if (state == State::Waiting) {
    const uint32_t now = millis();
    if (reached(now, expiresAt)) {
      fail(tr(STR_PORTAL_PAIR_EXPIRED));
    } else if (reached(now, pollAt)) {
      launchRequest(Operation::Poll);
    }
  }
}

void PortalPairingActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_PAIR_WITH_PORTAL));

  if (state == State::Waiting) {
    renderer.drawCenteredText(UI_12_FONT_ID, top, tr(STR_PORTAL_SCAN_OR_ENTER));
    renderer.drawCenteredText(UI_12_FONT_ID, top + 32, userCode.c_str(), true, EpdFontFamily::BOLD);
    const auto lines = renderer.wrappedText(UI_10_FONT_ID, verificationUri.c_str(), width - 32, 3);
    int y = top + 65;
    for (const auto& line : lines) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
      y += 22;
    }
    const int qrSpace = height - y - metrics.buttonHintsHeight - 24;
    if (qrSpace > 0) QrUtils::drawQrCode(renderer, Rect{16, y + 8, width - 32, qrSpace}, qrUri);
  } else if (state == State::Done) {
    const auto title =
        std::string(verification.opds.ok ? tr(STR_PORTAL_CONNECTED_TO) : tr(STR_PORTAL_SETUP_RESULT)) + " " + stackName;
    auto line = renderer.truncatedText(UI_12_FONT_ID, title.c_str(), width - 24);
    renderer.drawCenteredText(UI_12_FONT_ID, top + 42, line.c_str());
    const auto checkLabel = [](const portal::Check& check) {
      return check.ok ? tr(STR_OK_BUTTON) : tr(STR_CONNECTION_FAILED);
    };
    line = std::string(tr(STR_OPDS_SERVERS)) + ": " + checkLabel(verification.opds);
    renderer.drawCenteredText(UI_10_FONT_ID, top + 84, line.c_str());
    line = std::string(tr(STR_KOREADER_SYNC)) + ": " + (hasSync ? checkLabel(verification.kosync) : tr(STR_DISABLED));
    renderer.drawCenteredText(UI_10_FONT_ID, top + 112, line.c_str());
  } else {
    const char* text = state == State::Failed ? message : tr(STR_CONNECTING);
    renderer.drawCenteredText(UI_12_FONT_ID, top + 42, text);
  }
  const char* confirm = state == State::Done
                            ? tr(STR_OK_BUTTON)
                            : (state == State::Waiting || state == State::Failed ? tr(STR_PORTAL_URL) : "");
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), confirm, "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
