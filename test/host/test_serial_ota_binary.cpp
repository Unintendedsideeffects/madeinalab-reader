#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "network/ota/SerialOtaBinary.h"

namespace {
serial_ota::Header header(uint32_t size, uint32_t crc) {
  serial_ota::Header bytes{};
  for (int i = 0; i < 4; ++i) {
    bytes[i] = static_cast<uint8_t>(size >> (8 * i));
    bytes[4 + i] = static_cast<uint8_t>(crc >> (8 * i));
  }
  return bytes;
}
}  // namespace

TEST_CASE("Binary serial OTA parses a bounded manifest") {
  serial_ota::Manifest manifest;
  const std::string digest(64, 'a');
  REQUIRE(serial_ota::parseManifest("1234:" + digest, 1234, manifest));
  CHECK(manifest.size == 1234);
  CHECK(manifest.digest.front() == 0xaa);
  CHECK_FALSE(serial_ota::parseManifest("1235:" + digest, 1234, manifest));
  CHECK_FALSE(serial_ota::parseManifest("0:" + digest, 1234, manifest));
  CHECK_FALSE(serial_ota::parseManifest("42949672960:" + digest, UINT32_MAX, manifest));
  CHECK_FALSE(serial_ota::parseManifest("8:" + digest + "a", 1234, manifest));
  CHECK_FALSE(serial_ota::parseManifest("8:" + std::string(64, 'z'), 1234, manifest));
  CHECK(manifest.size == 1234);
}

TEST_CASE("Binary serial OTA frame CRC matches the standard check vector") {
  constexpr uint8_t bytes[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  CHECK(serial_ota::crc32(bytes, sizeof(bytes)) == 0xcbf43926);
}

TEST_CASE("Binary serial OTA rejects excess data and requires the complete image digest") {
  using namespace serial_ota;
  const Manifest manifest{static_cast<uint32_t>(kFrameBytes + 1), {}};
  BinaryTransfer transfer(manifest);
  std::vector<uint8_t> bytes(kFrameBytes, 0x5a);
  const auto crc = crc32(bytes.data(), bytes.size());
  CHECK(transfer.inspectHeader(header(0, 0)) == BinaryTransfer::Frame::Abort);
  CHECK(transfer.inspectHeader(header(0, 1)) == BinaryTransfer::Frame::Invalid);
  CHECK(transfer.inspectHeader(header(1, crc)) == BinaryTransfer::Frame::Invalid);
  CHECK_FALSE(transfer.acceptPayload(header(kFrameBytes, crc ^ 1), bytes.data()));
  CHECK(transfer.received() == 0);
  REQUIRE(transfer.acceptPayload(header(kFrameBytes, crc), bytes.data()));
  CHECK_FALSE(transfer.complete(manifest.digest));
  CHECK(transfer.inspectHeader(header(kFrameBytes, crc)) == BinaryTransfer::Frame::Invalid);
  const auto finalHeader = header(1, crc32(bytes.data(), 1));
  REQUIRE(transfer.acceptPayload(finalHeader, bytes.data()));
  CHECK(transfer.received() == kFrameBytes + 1);
  CHECK_FALSE(transfer.acceptPayload(finalHeader, bytes.data()));
  Digest wrong{};
  wrong.front() = 1;
  CHECK_FALSE(transfer.complete(wrong));
  CHECK(transfer.complete(manifest.digest));
}
