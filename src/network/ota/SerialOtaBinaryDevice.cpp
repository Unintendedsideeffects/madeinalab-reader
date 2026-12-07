#if !defined(SIMULATOR) && !defined(CROSSPOINT_HOST_BUILD)

#include "network/ota/SerialOtaBinaryDevice.h"

#include <Arduino.h>
#include <HeapGuard.h>
#include <Memory.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>

#include "network/ota/SerialOtaSession.h"

namespace serial_ota {
namespace {

// The host may submit the entire frame as one burst. HWCDC drops bytes once its RX queue fills.
constexpr size_t kOtaRxBytes = kFrameBytes + kHeaderBytes;
constexpr size_t kDefaultRxBytes = 256;  // Arduino HWCDC::begin default
constexpr uint32_t kTimeoutMs = 10000;
constexpr uint32_t kHeadroomBytes = heapguard::kCriticalFloorBytes;

bool readExact(HWCDC& serial, uint8_t* bytes, size_t count, bool watched) {
  uint32_t lastInput = millis();
  while (count != 0) {
    if (!serial || millis() - lastInput >= kTimeoutMs) return false;
    const size_t read = serial.read(bytes, count);
    if (read > count) return false;  // HWCDC returns size_t(-1) without an RX queue.
    if (read == 0) {
      if (watched) esp_task_wdt_reset();
      delay(1);
      continue;
    }
    bytes += read;
    count -= read;
    lastInput = millis();
  }
  return true;
}

const char* receiveFrames(HWCDC& serial, const Manifest& manifest, const OtaFlashOps& flash, uint8_t* buffer,
                          uint32_t& rxUs, uint32_t& flashUs) {
  BinaryTransfer transfer(manifest);
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  struct ShaCleanup {
    mbedtls_sha256_context& ctx;
    ~ShaCleanup() { mbedtls_sha256_free(&ctx); }
  } cleanup{sha};
  if (mbedtls_sha256_starts_ret(&sha, 0) != 0) return "hash-init";

  serial.printf("OTA_FAST_READY:%u\n", static_cast<unsigned>(kFrameBytes));
  const bool watched = esp_task_wdt_status(nullptr) == ESP_OK;
  while (const size_t size = transfer.nextSize()) {
    if (watched) esp_task_wdt_reset();
    Header header;
    const auto rxStart = micros();
    if (!readExact(serial, header.data(), header.size(), watched)) return "header-timeout";
    const auto frame = transfer.inspectHeader(header);
    if (frame == BinaryTransfer::Frame::Abort) return "aborted";
    if (frame != BinaryTransfer::Frame::Data) return "frame-length";
    if (!readExact(serial, buffer, size, watched)) return "payload-timeout";
    rxUs += micros() - rxStart;
    if (!transfer.acceptPayload(header, buffer)) return "frame-crc";
    // CRC passed. The RX queue holds one complete next frame while we hash
    // and write this one. Any flash failure still terminates the transfer.
    if (transfer.nextSize() != 0) {
      serial.printf("OTA_FAST_ACK:%lu\n", static_cast<unsigned long>(transfer.received()));
    }
    if (mbedtls_sha256_update_ret(&sha, buffer, size) != 0) return "hash-update";
    const auto writeStart = micros();
    if (!flash.write(flash.ctx, buffer, size)) return otaFlashOpsState(flash.ctx)->lastError;
    flashUs += micros() - writeStart;
  }

  Digest digest;
  if (mbedtls_sha256_finish_ret(&sha, digest.data()) != 0 || !transfer.complete(digest)) return "image-sha256";
  if (!flash.end(flash.ctx)) return otaFlashOpsState(flash.ctx)->lastError;
  return nullptr;
}

}  // namespace

bool receiveBinaryImage(HWCDC& serial, const Manifest& manifest, const OtaFlashOps& flash) {
  if (!heapguard::canAllocate(kFrameBytes + kOtaRxBytes, kHeadroomBytes)) {
    serial.println("OTA_FAST_ERR:low-memory");
    return false;
  }
  auto buffer = makeUniqueNoThrow<uint8_t[]>(kFrameBytes);
  if (!buffer) {
    serial.println("OTA_FAST_ERR:low-memory");
    return false;
  }
  if (serial.setRxBufferSize(kOtaRxBytes) != kOtaRxBytes) {
    serial.setRxBufferSize(kDefaultRxBytes);
    serial.println("OTA_FAST_ERR:rx-buffer");
    return false;
  }

  uint32_t rxUs = 0;
  uint32_t flashUs = 0;
  const auto prepareStart = micros();
  const bool prepared = flash.begin(flash.ctx);
  const auto prepareUs = micros() - prepareStart;
  const char* error = prepared ? receiveFrames(serial, manifest, flash, buffer.get(), rxUs, flashUs)
                               : otaFlashOpsState(flash.ctx)->lastError;
  if (error) {
    flash.abort(flash.ctx);
    // Discard any tail of the rejected binary frame before returning to text commands.
    const auto started = millis();
    auto lastInput = started;
    while (serial && millis() - started < 250 && millis() - lastInput < 25) {
      const auto count = serial.read(buffer.get(), kFrameBytes);
      if (count > 0) lastInput = millis();
      delay(1);
    }
  }
  buffer.reset();
  serial.setRxBufferSize(kDefaultRxBytes);
  if (error) {
    serial.printf("OTA_FAST_ERR:%s\n", error);
    return false;
  }

  constexpr char digits[] = "0123456789abcdef";
  char hex[65];
  for (size_t i = 0; i < manifest.digest.size(); ++i) {
    hex[2 * i] = digits[manifest.digest[i] >> 4];
    hex[2 * i + 1] = digits[manifest.digest[i] & 15];
  }
  hex[64] = '\0';
  serial.printf("OTA_FAST_STATS:prepare_us=%lu rx_us=%lu flash_us=%lu\n", static_cast<unsigned long>(prepareUs),
                static_cast<unsigned long>(rxUs), static_cast<unsigned long>(flashUs));
  serial.printf("OTA_FAST_DONE:%s\n", hex);
  return true;
}

}  // namespace serial_ota

#endif
