#pragma once

#include <cstddef>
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

  void ensureLoaded();
  void unload();
  bool loadFromFile();
  bool saveToFile() const;

  bool addBook(const std::string& path, const std::string& title = "", const std::string& author = "");
  bool removeBook(const std::string& path);
  bool toggleBook(const std::string& path, const std::string& title = "", const std::string& author = "");
  bool isFavorite(const std::string& path) const;

  const std::vector<FavoriteBook>& getBooks() const { return books; }
  size_t getCount() const { return books.size(); }

 private:
  FavoritesStore() = default;
  static std::string normalizePath(std::string path);
  static std::string titleFromPath(const std::string& path);

  std::vector<FavoriteBook> books;
  bool loaded = false;
};

#define FAVORITES FavoritesStore::getInstance()
