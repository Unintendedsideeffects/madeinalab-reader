#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace serial_ota {

constexpr size_t kFrameBytes = 16 * 1024;
constexpr size_t kHeaderBytes = 8;
using Digest = std::array<uint8_t, 32>;
using Header = std::array<uint8_t, kHeaderBytes>;

struct Manifest {
  uint32_t size = 0;
  Digest digest{};
};

bool parseManifest(std::string_view text, uint32_t partitionSize, Manifest& manifest);
uint32_t crc32(const uint8_t* bytes, size_t size);

class BinaryTransfer {
 public:
  enum class Frame { Data, Abort, Invalid };

  explicit BinaryTransfer(const Manifest& manifest) : manifest_(manifest) {}
  size_t nextSize() const;
  uint32_t received() const { return received_; }
  Frame inspectHeader(const Header& header) const;
  bool acceptPayload(const Header& header, const uint8_t* bytes);
  bool complete(const Digest& digest) const;

 private:
  Manifest manifest_;
  uint32_t received_ = 0;
};

}  // namespace serial_ota
