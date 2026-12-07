#include "features/if_found_screen/Registration.h"

#include <FeatureFlags.h>
#include <HalStorage.h>
#include <Logging.h>
#include <WebServer.h>

#include <new>
#include <string>

#include "SettingInfo.h"
#include "core/features/FeatureCatalog.h"
#include "core/registries/SettingsActionRegistry.h"
#include "core/registries/WebRouteRegistry.h"

#if ENABLE_IF_FOUND_SCREEN
#include "activities/apps/IfFoundActivity.h"
#include "util/IfFoundFile.h"
#endif

namespace features::if_found_screen {
namespace {

#if ENABLE_IF_FOUND_SCREEN
bool isSettingsActionSupported() { return core::FeatureCatalog::isEnabled("if_found_screen"); }

Activity* createSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, void* callbackCtx,
                                 void (*onComplete)(void* ctx), void (*onCompleteBool)(void* ctx, bool result)) {
  (void)callbackCtx;
  (void)onComplete;
  (void)onCompleteBool;
  return new (std::nothrow) IfFoundActivity(renderer, mappedInput);
}

bool shouldRegisterRoutes() { return core::FeatureCatalog::isEnabled("if_found_screen"); }

void handleGetIfFound(WebServer* server) {
  const std::string path = IfFoundFile::findPath();
  const std::string content = path.empty() ? std::string{} : IfFoundFile::readNormalized(path);
  server->send(200, "text/plain; charset=utf-8", content.c_str());
}

void handlePostIfFound(WebServer* server) {
  const String body = server->hasArg("plain") ? server->arg("plain") : server->arg("content");
  if (body.length() > IfFoundFile::MAX_BYTES) {
    server->send(413, "text/plain", "Content exceeds 8192 byte limit");
    return;
  }
  const std::string tmpPath = std::string(IfFoundFile::DEFAULT_PATH) + ".tmp";
  if (!Storage.writeFile(tmpPath.c_str(), body)) {
    server->send(500, "text/plain", "Failed to write /if_found.txt");
    return;
  }
  Storage.remove(IfFoundFile::DEFAULT_PATH);
  if (!Storage.rename(tmpPath.c_str(), IfFoundFile::DEFAULT_PATH)) {
    server->send(500, "text/plain", "Failed to save /if_found.txt");
    return;
  }
  LOG_INF("IFF", "Updated /if_found.txt (%u bytes)", static_cast<unsigned>(body.length()));
  server->send(200, "text/plain", "OK");
}

const core::WebRouteSpec kIfFoundRoutes[] = {
    {"/api/if-found", HTTP_GET, handleGetIfFound, nullptr},
    {"/api/if-found", HTTP_POST, handlePostIfFound, nullptr},
};
#endif

}  // namespace

void registerFeature() {
#if ENABLE_IF_FOUND_SCREEN
  core::SettingsActionEntry settingsEntry{};
  settingsEntry.action = SettingAction::IfFound;
  settingsEntry.isSupported = isSettingsActionSupported;
  settingsEntry.create = createSettingsActivity;
  core::SettingsActionRegistry::add(settingsEntry);

  core::WebRouteEntry webEntry{};
  webEntry.routeId = "if_found_screen";
  webEntry.shouldRegister = shouldRegisterRoutes;
  webEntry.routes = kIfFoundRoutes;
  webEntry.routeCount = sizeof(kIfFoundRoutes) / sizeof(kIfFoundRoutes[0]);
  core::WebRouteRegistry::add(webEntry);
#endif
}

}  // namespace features::if_found_screen
