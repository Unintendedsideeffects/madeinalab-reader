#pragma once
#include <Serialization.h>

#include <memory>
#include <string>

#include "Block.h"

class ImageBlock final : public Block {
 public:
  ImageBlock(const std::string& imagePath, int16_t width, int16_t height, const std::string& altText = "");
  ~ImageBlock() override = default;

  const std::string& getImagePath() const { return imagePath; }
  const std::string& getAltText() const { return altText; }
  int16_t getWidth() const { return width; }
  int16_t getHeight() const { return height; }

  BlockType getType() override { return IMAGE_BLOCK; }
  bool isEmpty() override { return false; }

  void render(GfxRenderer& renderer, const int x, const int y, const int fontId = -1);

  static const char* placeholderLabel(const std::string& altText);

  // Forget this session's decode failures so a transient memory/storage problem
  // is retried. The reader calls this on entry. Ported from upstream/develop.
  static void clearSessionRenderFailures();
  bool serialize(serialization::BufferedWriter& file);
  static std::unique_ptr<ImageBlock> deserialize(serialization::BufferedReader& file);

 private:
  void renderPlaceholder(GfxRenderer& renderer, int x, int y, int fontId) const;

  std::string imagePath;
  std::string altText;
  int16_t width;
  int16_t height;
};
