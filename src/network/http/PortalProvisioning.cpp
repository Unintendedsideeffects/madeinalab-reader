#include "network/http/PortalProvisioning.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <OpdsParser.h>
#include <esp_http_client.h>
#include <strings.h>

#include <cstdlib>

#include "core/features/FeatureModules.h"
#include "network/http/HttpDownloader.h"
#include "util/TimeSync.h"

extern "C" esp_err_t esp_crt_bundle_attach(void* conf);

namespace portal {
namespace {

constexpr int HTTP_BUF_SIZE = 2048;
constexpr char kPortalPath[] = "/.crosspoint/portal_url.txt";
constexpr char kPortalTempPath[] = "/.crosspoint/portal_url.tmp";
constexpr char kPortalBackupPath[] = "/.crosspoint/portal_url.bak";

esp_err_t onResponse(esp_http_client_event_t* event) {
  auto& reply = *static_cast<Reply*>(event->user_data);
  if (event->event_id == HTTP_EVENT_ON_HEADER && event->header_key && event->header_value &&
      strcasecmp(event->header_key, "Retry-After") == 0) {
    const char* value = event->header_value;
    char* end = nullptr;
    if (*value >= '0' && *value <= '9') {
      const auto seconds = std::strtoul(value, &end, 10);
      if (*end == '\0') reply.retryAfter = seconds > 900 ? 900 : static_cast<uint32_t>(seconds);
    }
  }
  if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
  const auto size = static_cast<size_t>(event->data_len);
  if (reply.error || size > core::kProvisioningBodyLimit - reply.body.size()) {
    reply.error = "Response too large";
    return ESP_FAIL;
  }
  reply.body.append(static_cast<const char*>(event->data), size);
  return ESP_OK;
}

void testOpds(const OpdsServer& server, Verification& result) {
  constexpr size_t kMaxFeedBytes = 512 * 1024;
  OpdsParser parser;
  size_t received = 0;
  const http_fetch::Result response = HttpDownloader::fetchUrlResult(
      server.url,
      [&](const uint8_t* bytes, const size_t count) {
        if (count > kMaxFeedBytes - received) return false;
        received += count;
        parser.write(bytes, count);
        return !parser.stopped();
      },
      server.username, server.password, false);
  parser.flush();
  const bool earlyStopOk = (response.reason == http_fetch::Reason::Aborted) && !parser.error() && parser.hasFeedRoot();
  result.opds.status = response.httpStatus;
  if (!response.ok() && !earlyStopOk) {
    result.opds.error = http_fetch::reasonName(response.reason);
  } else if (!parser || !parser.hasFeedRoot()) {
    result.opds.error = "Invalid OPDS feed";
  } else {
    result.opds.ok = true;
    result.entries = static_cast<int>(parser.getEntries().size());
  }
}

}  // namespace

Reply post(const std::string& url, const std::string& field, const std::string& value) {
  if (!core::isProvisioningHttpsUrl(url)) return {0, {}, "Invalid HTTPS URL"};
  if (ESP.getFreeHeap() < HttpDownloader::MIN_HEAP_FOR_HTTPS + 4096) return {0, {}, "Low memory"};
  TimeSync::ensureTrustedClock();
  std::string body;
  {
    JsonDocument doc;
    doc.to<JsonObject>();
    if (!field.empty()) doc[field] = value;
    serializeJson(doc, body);
  }

  Reply reply;
  esp_http_client_config_t config = {};
  config.url = url.c_str();
  config.method = HTTP_METHOD_POST;
  config.event_handler = onResponse;
  config.user_data = &reply;
  config.timeout_ms = 5000;
  config.buffer_size = HTTP_BUF_SIZE;
  config.buffer_size_tx = HTTP_BUF_SIZE;
  config.crt_bundle_attach = esp_crt_bundle_attach;
  config.disable_auto_redirect = true;
  config.max_authorization_retries = -1;
  auto client = esp_http_client_init(&config);
  if (!client) return {0, {}, "Could not initialize HTTPS"};
  if (esp_http_client_set_header(client, "Content-Type", "application/json") == ESP_OK &&
      esp_http_client_set_post_field(client, body.data(), static_cast<int>(body.size())) == ESP_OK) {
    const auto status = esp_http_client_perform(client);
    reply.status = esp_http_client_get_status_code(client);
    if (!reply.error && (status != ESP_OK || !esp_http_client_is_complete_data_received(client))) {
      reply.error = "HTTPS request failed";
    }
  } else {
    reply.error = "Could not prepare HTTPS request";
  }
  esp_http_client_cleanup(client);
  return reply;
}

Verification applyAndVerify(const core::StackProvisioning& config) {
  Verification result;
  result.kosync.error = "KOReader sync was not provided";
  if (!core::upsertProvisionedOpds(OPDS_STORE, config.opds)) {
    result.opds.error = "Could not save OPDS settings";
    result.kosync.error = "Setup was not applied";
    return result;
  }
  if (config.kosync && core::FeatureModules::hasCapability(core::Capability::KoreaderSync)) {
    core::applyProvisionedSync(*config.kosync);
  }
  testOpds(config.opds, result);
  if (config.kosync) result.kosync = testSync();
  return result;
}

bool isBaseUrl(const std::string& url) {
  return url.size() <= core::kProvisioningUrlLimit - 32 && core::isProvisioningHttpsUrl(url) &&
         url.find('?') == std::string::npos;
}

std::string loadBaseUrl() {
  HalFile file;
  if (!Storage.exists(kPortalPath) && Storage.exists(kPortalBackupPath)) {
    if (!Storage.openFileForRead("PORTAL", kPortalBackupPath, file)) return {};
  } else if (!Storage.openFileForRead("PORTAL", kPortalPath, file)) {
    return {};
  }
  const auto size = file.size();
  if (size == 0 || size > core::kProvisioningUrlLimit) return {};
  std::string url(size, '\0');
  if (file.read(reinterpret_cast<uint8_t*>(url.data()), size) != size) return {};
  const auto last = url.find_last_not_of("\r\n");
  if (last == std::string::npos) return {};
  url.resize(last + 1);
  return isBaseUrl(url) ? core::trimProvisioningUrl(std::move(url)) : std::string{};
}

bool saveBaseUrl(const std::string& url) {
  if (!isBaseUrl(url)) return false;
  const auto normalized = core::trimProvisioningUrl(url);
  Storage.mkdir("/.crosspoint");
  HalFile file;
  if (!Storage.openFileForWrite("PORTAL", kPortalTempPath, file)) return false;
  const bool written =
      file.write(reinterpret_cast<const uint8_t*>(normalized.data()), normalized.size()) == normalized.size();
  file.close();
  const bool hadPrevious = Storage.exists(kPortalPath);
  if (!written) {
    Storage.remove(kPortalTempPath);
    return false;
  }
  if (hadPrevious) {
    Storage.remove(kPortalBackupPath);
    if (!Storage.rename(kPortalPath, kPortalBackupPath)) {
      Storage.remove(kPortalTempPath);
      return false;
    }
  }
  if (!Storage.rename(kPortalTempPath, kPortalPath)) {
    if (hadPrevious) Storage.rename(kPortalBackupPath, kPortalPath);
    Storage.remove(kPortalTempPath);
    return false;
  }
  Storage.remove(kPortalBackupPath);
  return true;
}

}  // namespace portal
