#include "FavoritesStore.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstddef>
#include <utility>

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

bool FavoritesStore::parseFile(std::vector<FavoriteBook>& out) {
  out.clear();
  const std::string bakPath = std::string(kFavoritesFileJson) + ".bak";
  const std::string tmpPath = std::string(kFavoritesFileJson) + ".tmp";
  if (Storage.exists(bakPath.c_str())) {
    if (!Storage.exists(kFavoritesFileJson)) {
      if (!Storage.rename(bakPath.c_str(), kFavoritesFileJson)) {
        LOG_ERR("FAV", "Failed to recover %s from backup", kFavoritesFileJson);
        return false;
      }
      LOG_INF("FAV", "Recovered %s from backup", kFavoritesFileJson);
    } else {
      Storage.remove(bakPath.c_str());
    }
  }
  JsonSettingsIO::recoverInterruptedSave(kFavoritesFileJson, "FAV");
  if (!Storage.exists(kFavoritesFileJson)) {
    if (Storage.exists(tmpPath.c_str())) {
      LOG_ERR("FAV", "Failed to recover %s from interrupted save", kFavoritesFileJson);
      return false;
    }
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
  if (!doc.is<JsonObjectConst>()) {
    LOG_ERR("FAV", "Invalid favorites root JSON");
    return false;
  }
  if (!doc["books"].isNull() && !doc["books"].is<JsonArrayConst>()) {
    LOG_ERR("FAV", "Invalid favorites books field");
    return false;
  }

  if (doc["books"].is<JsonArrayConst>()) {
    for (JsonObjectConst obj : doc["books"].as<JsonArrayConst>()) {
      if (out.size() >= MAX_FAVORITES) break;
      const char* rawPath = obj["path"] | "";
      std::string path = normalizePath(rawPath);
      if (path.empty()) continue;
      const bool duplicate =
          std::any_of(out.begin(), out.end(), [&path](const FavoriteBook& b) { return b.path == path; });
      if (duplicate) continue;
      FavoriteBook entry;
      entry.path = std::move(path);
      entry.title = obj["title"] | "";
      if (entry.title.empty()) entry.title = titleFromPath(entry.path);
      entry.author = obj["author"] | "";
      out.push_back(std::move(entry));
    }
  }
  return true;
}

bool FavoritesStore::writeFile(const std::vector<FavoriteBook>& entries) {
  Storage.mkdir("/.crosspoint");
  JsonDocument doc;
  JsonArray arr = doc["books"].to<JsonArray>();
  for (const auto& b : entries) {
    JsonObject obj = arr.add<JsonObject>();
    obj["path"] = b.path;
    if (!b.title.empty()) obj["title"] = b.title;
    if (!b.author.empty()) obj["author"] = b.author;
  }
  std::string json;
  serializeJson(doc, json);
  const std::string tmpPath = std::string(kFavoritesFileJson) + ".tmp";
  const std::string bakPath = std::string(kFavoritesFileJson) + ".bak";
  bool writeOk = false;
  {
    HalFile file;
    if (!Storage.openFileForWrite("FAV", tmpPath, file)) {
      LOG_ERR("FAV", "Failed to open %s for write", tmpPath.c_str());
      return false;
    }
    const size_t written = file.write(static_cast<const void*>(json.data()), json.size());
    writeOk = (written == json.size()) && file.sync();
    file.close();
  }
  if (!writeOk) {
    LOG_ERR("FAV", "Failed to write %s", tmpPath.c_str());
    Storage.remove(tmpPath.c_str());
    return false;
  }

  Storage.remove(bakPath.c_str());
  const bool hadPrevious = Storage.exists(kFavoritesFileJson);
  if (hadPrevious && !Storage.rename(kFavoritesFileJson, bakPath.c_str())) {
    LOG_ERR("FAV", "Failed to back up %s before save", kFavoritesFileJson);
    Storage.remove(tmpPath.c_str());
    return false;
  }
  if (!Storage.rename(tmpPath.c_str(), kFavoritesFileJson)) {
    LOG_ERR("FAV", "Failed to rename %s into place", kFavoritesFileJson);
    if (hadPrevious) {
      Storage.rename(bakPath.c_str(), kFavoritesFileJson);
    }
    Storage.remove(tmpPath.c_str());
    return false;
  }
  Storage.remove(bakPath.c_str());
  return true;
}

bool FavoritesStore::isFavorite(const std::string& path) {
  const std::string norm = normalizePath(path);
  if (norm.empty()) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<FavoriteBook> books;
  if (!parseFile(books)) {
    return false;
  }
  return std::any_of(books.begin(), books.end(), [&norm](const FavoriteBook& b) { return b.path == norm; });
}

bool FavoritesStore::addBook(const std::string& path, const std::string& title, const std::string& author) {
  const std::string norm = normalizePath(path);
  if (norm.empty()) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<FavoriteBook> books;
  if (!parseFile(books)) {
    return false;
  }
  const bool alreadyPresent =
      std::any_of(books.begin(), books.end(), [&norm](const FavoriteBook& b) { return b.path == norm; });
  if (alreadyPresent || books.size() >= MAX_FAVORITES) {
    return false;
  }
  FavoriteBook entry;
  entry.path = norm;
  entry.title = title.empty() ? titleFromPath(norm) : title;
  entry.author = author;
  books.insert(books.begin(), std::move(entry));
  return writeFile(books);
}

bool FavoritesStore::removeBook(const std::string& path) {
  const std::string norm = normalizePath(path);
  if (norm.empty()) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<FavoriteBook> books;
  if (!parseFile(books)) {
    return false;
  }
  const auto it = std::find_if(books.begin(), books.end(), [&norm](const FavoriteBook& b) { return b.path == norm; });
  if (it == books.end()) {
    return false;
  }
  books.erase(it);
  return writeFile(books);
}

bool FavoritesStore::toggleBook(const std::string& path, const std::string& title, const std::string& author) {
  const std::string norm = normalizePath(path);
  if (norm.empty()) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<FavoriteBook> books;
  if (!parseFile(books)) {
    return false;
  }
  const auto it = std::find_if(books.begin(), books.end(), [&norm](const FavoriteBook& b) { return b.path == norm; });
  if (it != books.end()) {
    books.erase(it);
    return writeFile(books);
  }
  if (books.size() >= MAX_FAVORITES) {
    return false;
  }
  FavoriteBook entry;
  entry.path = norm;
  entry.title = title.empty() ? titleFromPath(norm) : title;
  entry.author = author;
  books.insert(books.begin(), std::move(entry));
  return writeFile(books);
}

bool FavoritesStore::updatePath(const std::string& from, const std::string& to) {
  const std::string normFrom = normalizePath(from);
  const std::string normTo = normalizePath(to);
  if (normFrom.empty() || normTo.empty() || normFrom == normTo) {
    return false;
  }

  std::lock_guard<std::mutex> lock(mutex);
  const std::string tmpPath = std::string(kFavoritesFileJson) + ".tmp";
  const std::string bakPath = std::string(kFavoritesFileJson) + ".bak";
  if (!Storage.exists(kFavoritesFileJson) && !Storage.exists(tmpPath.c_str()) && !Storage.exists(bakPath.c_str())) {
    return false;
  }

  std::vector<FavoriteBook> books;
  if (!parseFile(books)) {
    return false;
  }

  const auto fromIt =
      std::find_if(books.begin(), books.end(), [&normFrom](const FavoriteBook& b) { return b.path == normFrom; });
  if (fromIt == books.end()) {
    return false;
  }

  const auto toIt =
      std::find_if(books.begin(), books.end(), [&normTo](const FavoriteBook& b) { return b.path == normTo; });
  if (toIt != books.end()) {
    books.erase(fromIt);
  } else {
    fromIt->path = normTo;
  }
  return writeFile(books);
}

bool FavoritesStore::loadSnapshot(std::vector<FavoriteBook>& out) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!parseFile(out)) {
    out.clear();
    return false;
  }
  return true;
}
