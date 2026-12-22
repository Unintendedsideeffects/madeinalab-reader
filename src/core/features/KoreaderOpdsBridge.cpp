#include "core/features/KoreaderOpdsBridge.h"

#include <cstdint>

#include "OpdsServerStore.h"
#include "core/features/FeatureModules.h"
#include "util/UrlUtils.h"

namespace core {

namespace {

// BINARY == 1 (DocumentMatchMethod in lib/KOReaderSync/KOReaderCredentialStore.h).
constexpr uint8_t kMatchMethodBinary = 1;

std::string resolveSyncUrl(const OpdsServer& server, const std::string& explicitSyncUrl) {
  std::string syncUrl = explicitSyncUrl;
  if (syncUrl.empty()) {
    const std::string origin = UrlUtils::extractHost(server.url);
    if (origin.empty()) return "";
    syncUrl = origin + "/api/koreader";
  } else {
    while (!syncUrl.empty() && syncUrl.back() == '/') syncUrl.pop_back();
    if (UrlUtils::extractHost(syncUrl).empty()) return "";
  }
  return syncUrl;
}

void writeKoreaderCustomHeader(size_t slot, const std::string& name, const std::string& value) {
#if CROSSPOINT_HOST_BUILD
  if (test_hooks::setKoreaderCustomHeader) {
    test_hooks::setKoreaderCustomHeader(slot, name, value);
  } else
#endif
  {
    FeatureModules::setKoreaderCustomHeader(slot, name, value, false);
  }
}

}  // namespace

bool syncUrlNeedsExplicitCredentials(const OpdsServer& server, const std::string& syncUrl) {
  return !syncUrl.empty() && !UrlUtils::sameOrigin(server.url, syncUrl);
}

std::string applyOpdsServerToKoreaderSync(const OpdsServer& server, const std::string& explicitSyncUrl) {
  if (syncUrlNeedsExplicitCredentials(server, explicitSyncUrl)) {
    return "";
  }
  const std::string syncUrl = resolveSyncUrl(server, explicitSyncUrl);
  if (syncUrl.empty()) {
    return "";
  }

  FeatureModules::setKoreaderServerUrl(syncUrl, false);
  FeatureModules::setKoreaderUsername(server.username, false);
  FeatureModules::setKoreaderPassword(server.password, false);
  FeatureModules::setKoreaderMatchMethod(kMatchMethodBinary, false);
  for (size_t i = 0; i < OpdsServer::MAX_CUSTOM_HEADERS; ++i) {
    writeKoreaderCustomHeader(i, server.customHeaders[i].name, server.customHeaders[i].value);
  }
  FeatureModules::saveKoreaderSettings();

  return syncUrl;
}

std::string applyOpdsServerToKoreaderSync(const OpdsServer& server, const std::string& explicitSyncUrl,
                                          const OpdsCredentials& explicitCredentials) {
  const std::string syncUrl = resolveSyncUrl(server, explicitSyncUrl);
  if (syncUrl.empty()) {
    return "";
  }

  FeatureModules::setKoreaderServerUrl(syncUrl, false);
  FeatureModules::setKoreaderUsername(explicitCredentials.username, false);
  FeatureModules::setKoreaderPassword(explicitCredentials.password, false);
  FeatureModules::setKoreaderMatchMethod(kMatchMethodBinary, false);
  for (size_t i = 0; i < OpdsServer::MAX_CUSTOM_HEADERS; ++i) {
    writeKoreaderCustomHeader(i, "", "");
  }
  FeatureModules::saveKoreaderSettings();

  return syncUrl;
}

#if CROSSPOINT_HOST_BUILD
namespace test_hooks {
std::string (*getKoreaderUsername)() = nullptr;
std::string (*getKoreaderPassword)() = nullptr;
std::string (*getKoreaderServerUrl)() = nullptr;
void (*setKoreaderCustomHeader)(size_t, const std::string&, const std::string&) = nullptr;
}  // namespace test_hooks
#endif

OpdsCredentials effectiveOpdsCredentials(const OpdsServer& server) {
  if (!server.username.empty()) {
    return {server.username, server.password};
  }

#if CROSSPOINT_HOST_BUILD
  std::string koUsername =
      test_hooks::getKoreaderUsername ? test_hooks::getKoreaderUsername() : FeatureModules::getKoreaderUsername();
#else
  std::string koUsername = FeatureModules::getKoreaderUsername();
#endif

  if (!koUsername.empty()) {
    std::string serverHost = UrlUtils::extractHost(server.url);
#if CROSSPOINT_HOST_BUILD
    std::string koServerUrl =
        test_hooks::getKoreaderServerUrl ? test_hooks::getKoreaderServerUrl() : FeatureModules::getKoreaderServerUrl();
#else
    std::string koServerUrl = FeatureModules::getKoreaderServerUrl();
#endif
    std::string koServerHost = UrlUtils::extractHost(koServerUrl);
    if (!serverHost.empty() && serverHost == koServerHost) {
#if CROSSPOINT_HOST_BUILD
      std::string koPassword =
          test_hooks::getKoreaderPassword ? test_hooks::getKoreaderPassword() : FeatureModules::getKoreaderPassword();
#else
      std::string koPassword = FeatureModules::getKoreaderPassword();
#endif
      return {koUsername, koPassword};
    }
  }

  return {"", ""};
}

}  // namespace core
