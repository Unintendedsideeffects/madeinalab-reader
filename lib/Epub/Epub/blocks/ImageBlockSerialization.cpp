#include <HalStorage.h>
#include <Logging.h>
#include <Serialization.h>

#include "ImageBlock.h"

namespace {
constexpr size_t kMaxSerializedAltBytes = 256;

std::string trimAltText(const std::string& raw) {
  std::string out;
  out.reserve(raw.size() < kMaxSerializedAltBytes ? raw.size() : kMaxSerializedAltBytes);
  bool prevSpace = true;
  for (const char ch : raw) {
    const unsigned char u = static_cast<unsigned char>(ch);
    const bool isSpace = (u == ' ' || u == '\t' || u == '\r' || u == '\n');
    if (isSpace) {
      if (!prevSpace && out.size() < kMaxSerializedAltBytes) {
        out.push_back(' ');
      }
      prevSpace = true;
    } else if (u >= 0x20) {
      if (out.size() >= kMaxSerializedAltBytes) break;
      out.push_back(ch);
      prevSpace = false;
    }
  }
  while (!out.empty() && out.back() == ' ') {
    out.pop_back();
  }
  return out;
}
}  // namespace

ImageBlock::ImageBlock(const std::string& imagePath, const int16_t width, const int16_t height,
                       const std::string& altText)
    : imagePath(imagePath), altText(trimAltText(altText)), width(width), height(height) {}

const char* ImageBlock::placeholderLabel(const std::string& altText) {
  return altText.empty() ? "Image unavailable" : altText.c_str();
}

bool ImageBlock::serialize(serialization::BufferedWriter& file) {
  serialization::writeString(file, imagePath);
  serialization::writePod(file, width);
  serialization::writePod(file, height);
  serialization::writeString(file, altText);
  return true;
}

std::unique_ptr<ImageBlock> ImageBlock::deserialize(serialization::BufferedReader& file) {
  std::string path;
  if (!serialization::readString(file, path)) {
    LOG_ERR("IMG", "Deserialization failed: could not read image path");
    return nullptr;
  }
  int16_t width = 0;
  int16_t height = 0;
  if (!serialization::readPod(file, width) || !serialization::readPod(file, height)) {
    LOG_ERR("IMG", "Deserialization failed: truncated image metadata");
    return nullptr;
  }
  std::string alt;
  if (!serialization::readString(file, alt)) {
    LOG_ERR("IMG", "Deserialization failed: truncated image alt text");
    return nullptr;
  }
  auto* block = new (std::nothrow) ImageBlock(path, width, height, alt);
  if (!block) {
    LOG_ERR("IMG", "OOM: ImageBlock");
    return nullptr;
  }
  return std::unique_ptr<ImageBlock>(block);
}
