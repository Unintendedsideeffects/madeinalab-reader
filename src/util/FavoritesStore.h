#pragma once

#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

struct FavoriteBook {
  std::string path;
  std::string title;
  std::string author;
};

class FavoritesStore {
 public:
  static constexpr size_t MAX_FAVORITES = 64;

  static FavoritesStore& getInstance();

  bool addBook(const std::string& path, const std::string& title = "", const std::string& author = "");
  bool removeBook(const std::string& path);
  bool toggleBook(const std::string& path, const std::string& title = "", const std::string& author = "");
  bool updatePath(const std::string& from, const std::string& to);
  bool isFavorite(const std::string& path);
  bool loadSnapshot(std::vector<FavoriteBook>& out);

 private:
  FavoritesStore() = default;
  static std::string normalizePath(std::string path);
  static std::string titleFromPath(const std::string& path);
  static bool parseFile(std::vector<FavoriteBook>& out);
  static bool writeFile(const std::vector<FavoriteBook>& entries);

  // std::mutex (not a FreeRTOS semaphore) so host-test and simulator builds
  // compile unchanged; on ESP32 it maps to a FreeRTOS mutex.
  mutable std::mutex mutex;
};

#define FAVORITES FavoritesStore::getInstance()
