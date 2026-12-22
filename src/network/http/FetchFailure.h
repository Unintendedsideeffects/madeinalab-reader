#pragma once

#include <cstddef>
#include <cstdint>

namespace http_fetch {

enum class Reason : uint8_t {
  Ok,
  LowMemory,
  AllocationFailure,
  IncompleteBody,
  InvalidXml,
  Authentication,
  TlsHandshake,
  Connect,
  HttpStatus,
  Aborted,
  Unknown,
};

struct TransportDiagnostics {
  int transportErr = 0;  // esp_err_t from esp_http_client_perform (e.g. 0x7002)
  int espTlsErr = 0;     // esp_err_t from esp_tls_get_and_clear_last_error (e.g. 0x8001 DNS, 0x8004 TCP)
  int mbedtlsErr = 0;    // mbedTLS error code (e.g. -0x7F00 SSL_ALLOC_FAILED)
  int certFlags = 0;     // mbedTLS X.509 verification failure flags
  int sockErrno = 0;     // lwIP socket errno from esp_http_client_get_errno
  int rssi = 0;          // WiFi RSSI in dBm (0 if unavailable)
  uint32_t elapsedMs = 0;
};

struct Result {
  Reason reason = Reason::Unknown;
  int httpStatus = 0;
  TransportDiagnostics diag{};
  bool ok() const { return reason == Reason::Ok; }
};

struct ClassifyInput {
  bool https = false;
  bool admitted = true;
  bool clientAllocated = true;
  int transportErr = 0;
  int httpStatus = 0;
  bool writeOk = true;
  bool aborted = false;
  bool overflowed = false;
  size_t expectedBody = 0;
  size_t receivedBody = 0;
  // esp_http_client_perform returns ESP_OK when a read stalls mid-body (it treats
  // the error as end of stream). For a chunked reply there is no Content-Length to
  // compare against, so only the client's own completeness flag catches the cut.
  bool bodyComplete = true;
  uint32_t freeHeap = 0;
  uint32_t minHeapForTls = 38000;
  int espTlsErr = 0;
  int mbedtlsErr = 0;
  int certFlags = 0;
};

constexpr int kEspOk = 0;
constexpr int kEspFail = -1;
constexpr int kEspErrNoMem = 0x101;
constexpr int kEspErrHttpMaxRedirect = 0x7001;
constexpr int kEspErrHttpConnect = 0x7002;
constexpr int kEspErrHttpConnecting = 0x7006;
constexpr int kEspErrHttpIncompleteData = 0x700C;

// mbedTLS allocation failure codes (negative in mbedTLS; ESP-IDF's esp-tls
// event tracker negates them before storing, so both signs appear in practice).
constexpr int kMbedtlsErrSslAllocFailed = -0x7F00;
constexpr int kMbedtlsErrX509AllocFailed = -0x2880;
constexpr int kMbedtlsErrPkAllocFailed = -0x3F80;
constexpr int kMbedtlsErrMpiAllocFailed = -0x0010;

// Fast connect failures (< 3 s) are eligible for a single bounded retry;
// full 15 s timeouts against a dead/unreachable host must not double the wait.
constexpr uint32_t kFastConnectRetryMaxElapsedMs = 3000;

constexpr bool matchesMbedtlsCode(const int err, const int negCode) { return err == negCode || err == -negCode; }

constexpr bool isTlsAllocationFailure(const int espTlsErr, const int mbedtlsErr) {
  return espTlsErr == kEspErrNoMem || matchesMbedtlsCode(mbedtlsErr, kMbedtlsErrSslAllocFailed) ||
         matchesMbedtlsCode(mbedtlsErr, kMbedtlsErrX509AllocFailed) ||
         matchesMbedtlsCode(mbedtlsErr, kMbedtlsErrPkAllocFailed) ||
         matchesMbedtlsCode(mbedtlsErr, kMbedtlsErrMpiAllocFailed);
}

struct ConnectRetryInput {
  int attempt = 0;
  Reason reason = Reason::Unknown;
  bool https = false;
  int httpStatus = 0;
  size_t receivedBody = 0;
  int espTlsErr = 0;
  int mbedtlsErr = 0;
  int certFlags = 0;
  uint32_t elapsedMs = 0;
  uint32_t freeHeap = 0;
  uint32_t minHeapForTls = 38000;
};

// Bounded single retry safety net for fast transient connect failures (e.g.
// dropped DNS/TCP packet on weak Wi-Fi). Never retries HTTP status/auth errors,
// certificate failures, TLS OOM, low memory, mid-stream drops, or slow timeouts.
constexpr bool shouldRetryFastConnect(const ConnectRetryInput& in) {
  if (in.attempt != 0) {
    return false;
  }
  if (in.reason != Reason::Connect) {
    return false;
  }
  if (in.httpStatus != 0 || in.receivedBody != 0) {
    return false;
  }
  if (in.certFlags != 0 || isTlsAllocationFailure(in.espTlsErr, in.mbedtlsErr)) {
    return false;
  }
  if (in.https && in.freeHeap < in.minHeapForTls) {
    return false;
  }
  return in.elapsedMs <= kFastConnectRetryMaxElapsedMs;
}

constexpr const char* reasonName(const Reason reason) {
  switch (reason) {
    case Reason::Ok:
      return "ok";
    case Reason::LowMemory:
      return "low memory";
    case Reason::AllocationFailure:
      return "allocation failure";
    case Reason::IncompleteBody:
      return "incomplete body";
    case Reason::InvalidXml:
      return "invalid XML";
    case Reason::Authentication:
      return "authentication";
    case Reason::TlsHandshake:
      return "tls handshake";
    case Reason::Connect:
      return "connect";
    case Reason::HttpStatus:
      return "http status";
    case Reason::Aborted:
      return "aborted";
    case Reason::Unknown:
      return "unknown";
  }
  return "unknown";
}

constexpr bool logAsError(const Reason reason) {
  switch (reason) {
    case Reason::Ok:
    case Reason::LowMemory:
    case Reason::AllocationFailure:
    case Reason::Authentication:
    case Reason::Aborted:
      return false;
    case Reason::IncompleteBody:
    case Reason::InvalidXml:
    case Reason::TlsHandshake:
    case Reason::Connect:
    case Reason::HttpStatus:
    case Reason::Unknown:
      return true;
  }
  return true;
}

constexpr Reason classify(const ClassifyInput& input) {
  if (!input.admitted) {
    return Reason::LowMemory;
  }
  if (!input.clientAllocated) {
    return Reason::AllocationFailure;
  }
  if (input.aborted) {
    return Reason::Aborted;
  }
  if (input.overflowed) {
    return Reason::IncompleteBody;
  }
  if (input.httpStatus == 401 || input.httpStatus == 403) {
    return Reason::Authentication;
  }
  if (input.transportErr == kEspErrNoMem || isTlsAllocationFailure(input.espTlsErr, input.mbedtlsErr)) {
    return Reason::AllocationFailure;
  }
  if (input.transportErr != kEspOk) {
    if (input.https && input.freeHeap < input.minHeapForTls) {
      return Reason::LowMemory;
    }
    if (input.certFlags != 0) {
      return Reason::TlsHandshake;
    }
    if (input.transportErr == kEspErrHttpIncompleteData) {
      return Reason::IncompleteBody;
    }
    if (input.transportErr == kEspErrHttpConnect || input.transportErr == kEspErrHttpConnecting) {
      return Reason::Connect;
    }
    if (input.https) {
      return Reason::TlsHandshake;
    }
    return Reason::Connect;
  }
  if (input.httpStatus != 0 && input.httpStatus != 200) {
    return Reason::HttpStatus;
  }
  if (!input.writeOk) {
    return Reason::IncompleteBody;
  }
  if (input.expectedBody > 0 && input.receivedBody < input.expectedBody) {
    return Reason::IncompleteBody;
  }
  if (!input.bodyComplete) {
    return Reason::IncompleteBody;
  }
  return Reason::Ok;
}

constexpr Reason classifyParse(const bool parserError, const bool truncated, const size_t entryCount) {
  if (parserError) {
    return Reason::InvalidXml;
  }
  if (truncated && entryCount == 0) {
    return Reason::IncompleteBody;
  }
  return Reason::Ok;
}

// Single completeness rule for downloadToFile:
// - chunked: incomplete when esp_http_client_is_complete_data_received() is false;
// - Content-Length known (expectedBytes > 0): incomplete when receivedBytes != expectedBytes;
// - neither (close-delimited): length cannot be verified, so not incomplete.
// Zero-byte downloads are handled separately by the caller.
constexpr bool downloadIsIncomplete(const bool chunked, const size_t expectedBytes, const size_t receivedBytes,
                                    const bool clientSaysComplete) {
  if (chunked) {
    return !clientSaysComplete;
  }
  if (expectedBytes > 0) {
    return receivedBytes != expectedBytes;
  }
  return false;
}

}  // namespace http_fetch
