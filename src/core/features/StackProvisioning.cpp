#include "core/features/StackProvisioning.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <string_view>

#include "core/features/FeatureModules.h"

namespace core {
namespace {

bool validField(std::string_view value, size_t limit) {
  return !value.empty() && value.size() <= limit &&
         std::none_of(value.begin(), value.end(), [](unsigned char ch) { return ch <= 31 || ch == 127; });
}

std::string readField(JsonObjectConst object, const char* key) {
  const auto value = object[key].as<JsonString>();
  return value.isNull() ? std::string{} : std::string(value.c_str(), value.size());
}

template <typename Config>
bool readAccount(JsonObjectConst object, Config& config) {
  config.url = readField(object, "url");
  config.username = readField(object, "username");
  config.password = readField(object, "password");
  return isProvisioningHttpsUrl(config.url) && validField(config.username, 127) && validField(config.password, 127);
}

}  // namespace

bool isProvisioningHttpsUrl(const std::string& url) {
  if (!validField(url, kProvisioningUrlLimit) || url.compare(0, 8, "https://") != 0 ||
      url.find_first_of(" \\#") != std::string::npos) {
    return false;
  }
  const auto authority = std::string_view(url).substr(8);
  const auto host = authority.substr(0, authority.find_first_of("/?"));
  return !host.empty() && host.front() != ':' && host.find('@') == std::string_view::npos;
}

std::string trimProvisioningUrl(std::string url) {
  if (url.find('?') == std::string::npos) {
    while (!url.empty() && url.back() == '/') {
      url.pop_back();
    }
  }
  return url;
}

std::optional<StackProvisioning> parseStackProvisioning(const std::string& json) {
  if (json.size() > kProvisioningBodyLimit) return std::nullopt;
  JsonDocument doc;
  if (deserializeJson(doc, json, DeserializationOption::NestingLimit(4)) || !doc["version"].is<int>() ||
      doc["version"].as<int>() != 1) {
    return std::nullopt;
  }

  StackProvisioning config;
  config.opds.name = readField(doc.as<JsonObjectConst>(), "name");
  if (!validField(config.opds.name, 63) || !readAccount(doc["opds"].as<JsonObjectConst>(), config.opds)) {
    return std::nullopt;
  }

  if (!doc["kosync"].isUnbound()) {
    auto& sync = config.kosync.emplace();
    const auto object = doc["kosync"].as<JsonObjectConst>();
    const auto method = readField(object, "matchMethod");
    if (!readAccount(object, sync) || sync.url.find('?') != std::string::npos ||
        (method != "binary" && method != "filename")) {
      return std::nullopt;
    }
    sync.url = trimProvisioningUrl(std::move(sync.url));
    sync.matchMethod = method == "binary" ? 1 : 0;
  }
  return config;
}

bool upsertProvisionedOpds(OpdsServerStore& store, const OpdsServer& server) {
  store.ensureLoaded();
  const auto& servers = store.getServers();
  const auto url = trimProvisioningUrl(server.url);
  // Prefer the URL match when the URL and name point to different entries.
  auto match = std::find_if(servers.begin(), servers.end(),
                            [&](const auto& entry) { return trimProvisioningUrl(entry.url) == url; });
  if (match == servers.end() && !server.name.empty()) {
    match = std::find_if(servers.begin(), servers.end(), [&](const auto& entry) { return entry.name == server.name; });
  }
  if (match == servers.end()) return store.addServer(server);
  auto updated = server;
  updated.downloadFolder = match->downloadFolder;
  return store.updateServer(static_cast<size_t>(match - servers.begin()), updated);
}

void applyProvisionedSync(const SyncProvisioning& sync) {
  FeatureModules::setKoreaderServerUrl(sync.url, false);
  FeatureModules::setKoreaderUsername(sync.username, false);
  FeatureModules::setKoreaderPassword(sync.password, false);
  FeatureModules::setKoreaderMatchMethod(sync.matchMethod, false);
  for (size_t slot = 0; slot < OpdsServer::MAX_CUSTOM_HEADERS; ++slot) {
    FeatureModules::setKoreaderCustomHeader(slot, "", "", false);
  }
  FeatureModules::saveKoreaderSettings();
}

}  // namespace core
