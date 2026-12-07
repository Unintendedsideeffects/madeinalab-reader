#include "network/ota/SerialOtaBinary.h"

#include <algorithm>

namespace serial_ota {
namespace {

uint32_t readLe32(const uint8_t* bytes) {
  return uint32_t{bytes[0]} | (uint32_t{bytes[1]} << 8) | (uint32_t{bytes[2]} << 16) | (uint32_t{bytes[3]} << 24);
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

}  // namespace

bool parseManifest(std::string_view text, uint32_t partitionSize, Manifest& manifest) {
  const size_t colon = text.find(':');
  if (colon == 0 || colon == text.npos || text.size() - colon - 1 != 64) return false;
  Manifest parsed;
  for (const char digit : text.substr(0, colon)) {
    if (digit < '0' || digit > '9') return false;
    const auto value = static_cast<uint32_t>(digit - '0');
    if (value > partitionSize || parsed.size > (partitionSize - value) / 10) return false;
    parsed.size = parsed.size * 10 + value;
  }
  if (parsed.size == 0) return false;
  for (size_t i = 0; i < parsed.digest.size(); ++i) {
    const int high = hexDigit(text[colon + 1 + i * 2]);
    const int low = hexDigit(text[colon + 2 + i * 2]);
    if (high < 0 || low < 0) return false;
    parsed.digest[i] = static_cast<uint8_t>((high << 4) | low);
  }
  manifest = parsed;
  return true;
}

uint32_t crc32(const uint8_t* bytes, size_t size) {
  uint32_t crc = UINT32_MAX;
  for (size_t i = 0; i < size; ++i) {
    crc ^= bytes[i];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
  }
  return ~crc;
}

size_t BinaryTransfer::nextSize() const {
  return std::min(kFrameBytes, static_cast<size_t>(manifest_.size - received_));
}

BinaryTransfer::Frame BinaryTransfer::inspectHeader(const Header& header) const {
  const auto length = readLe32(header.data());
  if (length == 0 && readLe32(header.data() + 4) == 0) return Frame::Abort;
  return length > 0 && length == nextSize() ? Frame::Data : Frame::Invalid;
}

bool BinaryTransfer::acceptPayload(const Header& header, const uint8_t* bytes) {
  if (inspectHeader(header) != Frame::Data || crc32(bytes, nextSize()) != readLe32(header.data() + 4)) return false;
  received_ += nextSize();
  return true;
}

bool BinaryTransfer::complete(const Digest& digest) const {
  return received_ == manifest_.size && digest == manifest_.digest;
}

}  // namespace serial_ota
