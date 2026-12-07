#include "features/favorites_app/Registration.h"

#include <ArduinoJson.h>
#include <FeatureFlags.h>
#include <WebServer.h>

#include <new>
#include <string>

#include "SettingInfo.h"
#include "core/features/FeatureCatalog.h"
#include "core/registries/SettingsActionRegistry.h"
#include "core/registries/WebRouteRegistry.h"

#if ENABLE_FAVORITES_APP
#include "activities/apps/FavoritesActivity.h"
#include "util/FavoritesStore.h"
#endif

namespace features::favorites_app {
namespace {

#if ENABLE_FAVORITES_APP
bool isSettingsActionSupported() { return core::FeatureCatalog::isEnabled("favorites_app"); }

Activity* createSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, void* callbackCtx,
                                 void (*onComplete)(void* ctx), void (*onCompleteBool)(void* ctx, bool result)) {
  (void)callbackCtx;
  (void)onComplete;
  (void)onCompleteBool;
  return new (std::nothrow) FavoritesActivity(renderer, mappedInput);
}

bool shouldRegisterRoutes() { return core::FeatureCatalog::isEnabled("favorites_app"); }

void handleGetFavorites(WebServer* server) {
  FAVORITES.ensureLoaded();
  JsonDocument doc;
  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& b : FAVORITES.getBooks()) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = b.path;
    obj["title"] = b.title;
    obj["author"] = b.author;
  }
  String out;
  serializeJson(doc, out);
  FAVORITES.unload();
  server->send(200, "application/json", out);
}

void handlePostFavorites(WebServer* server) {
  JsonDocument doc;
  const auto err = deserializeJson(doc, server->arg("plain"));
  if (err) {
    server->send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }
  const std::string path = doc["path"] | "";
  if (path.empty()) {
    server->send(400, "application/json", "{\"error\":\"path required\"}");
    return;
  }
  const std::string action = doc["action"] | "toggle";
  const std::string title = doc["title"] | "";
  const std::string author = doc["author"] | "";
  bool ok = false;
  if (action == "add") {
    ok = FAVORITES.addBook(path, title, author);
  } else if (action == "remove") {
    ok = FAVORITES.removeBook(path);
  } else {
    ok = FAVORITES.toggleBook(path, title, author);
  }
  FAVORITES.unload();
  server->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

const core::WebRouteSpec kFavoritesRoutes[] = {
    {"/api/favorites", HTTP_GET, handleGetFavorites, nullptr},
    {"/api/favorites", HTTP_POST, handlePostFavorites, nullptr},
};
#endif

}  // namespace

void registerFeature() {
#if ENABLE_FAVORITES_APP
  core::SettingsActionEntry settingsEntry{};
  settingsEntry.action = SettingAction::Favorites;
  settingsEntry.isSupported = isSettingsActionSupported;
  settingsEntry.create = createSettingsActivity;
  core::SettingsActionRegistry::add(settingsEntry);

  core::WebRouteEntry webEntry{};
  webEntry.routeId = "favorites_app";
  webEntry.shouldRegister = shouldRegisterRoutes;
  webEntry.routes = kFavoritesRoutes;
  webEntry.routeCount = sizeof(kFavoritesRoutes) / sizeof(kFavoritesRoutes[0]);
  core::WebRouteRegistry::add(webEntry);
#endif
}

}  // namespace features::favorites_app
