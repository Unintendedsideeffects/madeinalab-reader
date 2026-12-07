#include "FavoritesStore.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>

#include "JsonSettingsIO.h"

namespace {
constexpr const char* kFavoritesFileJson = "/.crosspoint/favorites.json";
}  // namespace

FavoritesStore& FavoritesStore::getInstance() {
  static FavoritesStore instance;
  return instance;
}

std::string FavoritesStore::normalizePath(std::string path) {
  std::replace(path.begin(), path.end(), '\\', '/');
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  if (!path.empty() && path.front() != '/') {
    path.insert(path.begin(), '/');
  }
  return path;
}

std::string FavoritesStore::titleFromPath(const std::string& path) {
  const auto slash = path.find_last_of('/');
  std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
  const auto dot = name.rfind('.');
  if (dot != std::string::npos && dot > 0) {
    name.resize(dot);
  }
  return name;
}

void FavoritesStore::ensureLoaded() {
  if (!loaded) {
    loadFromFile();
  }
}

void FavoritesStore::unload() {
  books.clear();
  books.shrink_to_fit();
  loaded = false;
}

bool FavoritesStore::loadFromFile() {
  books.clear();
  loaded = true;
  JsonSettingsIO::recoverInterruptedSave(kFavoritesFileJson, "FAV");
  if (!Storage.exists(kFavoritesFileJson)) {
    return true;
  }

  HalFile file;
  if (!Storage.openFileForRead("FAV", kFavoritesFileJson, file)) {
    return false;
  }
  JsonDocument doc;
  const auto err = deserializeJson(doc, file);
  file.close();
  if (err) {
    LOG_ERR("FAV", "JSON parse error: %s", err.c_str());
    return false;
  }

  if (doc["books"].is<JsonArrayConst>()) {
    for (JsonObjectConst obj : doc["books"].as<JsonArrayConst>()) {
      if (books.size() >= MAX_FAVORITES) break;
      const char* rawPath = obj["path"] | "";
      std::string path = normalizePath(rawPath);
      if (path.empty()) continue;
      if (isFavorite(path)) continue;
      FavoriteBook entry;
      entry.path = std::move(path);
      entry.title = obj["title"] | "";
      if (entry.title.empty()) entry.title = titleFromPath(entry.path);
      entry.author = obj["author"] | "";
      books.push_back(std::move(entry));
    }
  }
  return true;
}

bool FavoritesStore::saveToFile() const {
  Storage.mkdir("/.crosspoint");
  JsonDocument doc;
  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& b : books) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = b.path;
    if (!b.title.empty()) obj["title"] = b.title;
    if (!b.author.empty()) obj["author"] = b.author;
  }
  String json;
  serializeJson(doc, json);
  const std::string tmpPath = std::string(kFavoritesFileJson) + ".tmp";
  if (!Storage.writeFile(tmpPath.c_str(), json)) {
    return false;
  }
  Storage.remove(kFavoritesFileJson);
  return Storage.rename(tmpPath.c_str(), kFavoritesFileJson);
}

bool FavoritesStore::isFavorite(const std::string& path) const {
  const std::string norm = normalizePath(path);
  return std::any_of(books.begin(), books.end(), [&norm](const FavoriteBook& b) { return b.path == norm; });
}

bool FavoritesStore::addBook(const std::string& path, const std::string& title, const std::string& author) {
  ensureLoaded();
  const std::string norm = normalizePath(path);
  if (norm.empty() || isFavorite(norm) || books.size() >= MAX_FAVORITES) {
    return false;
  }
  FavoriteBook entry;
  entry.path = norm;
  entry.title = title.empty() ? titleFromPath(norm) : title;
  entry.author = author;
  books.insert(books.begin(), std::move(entry));
  return saveToFile();
}

bool FavoritesStore::removeBook(const std::string& path) {
  ensureLoaded();
  const std::string norm = normalizePath(path);
  const auto it = std::remove_if(books.begin(), books.end(), [&norm](const FavoriteBook& b) { return b.path == norm; });
  if (it == books.end()) return false;
  books.erase(it, books.end());
  return saveToFile();
}

bool FavoritesStore::toggleBook(const std::string& path, const std::string& title, const std::string& author) {
  ensureLoaded();
  if (isFavorite(path)) {
    return removeBook(path);
  }
  return addBook(path, title, author);
}
