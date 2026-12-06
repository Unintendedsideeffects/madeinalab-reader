#pragma once

#include "KOReaderSyncClient.h"

enum class KoSyncRequest { Other, GetProgress };
enum class KoSyncTransport { Completed, Failed, AllocationFailed };

// IDF 4.4's transport error tracker stores the negated mbedTLS return code.
constexpr bool koSyncTlsAllocationFailed(int code) {
  constexpr int sslAllocFailed = 0x7F00;
  constexpr int x509AllocFailed = 0x2880;
  return code == sslAllocFailed || code == -sslAllocFailed || code == x509AllocFailed || code == -x509AllocFailed;
}

inline KOReaderSyncClient::Error koSyncResponseError(int status, KoSyncTransport transport, bool overflowed,
                                                     KoSyncRequest request = KoSyncRequest::Other) {
  // The HTTP client can surface a transport error after receiving the status.
  // These outcomes don't depend on a complete response body.
  if (status == 401) return KOReaderSyncClient::AUTH_FAILED;
  if (request == KoSyncRequest::GetProgress && (status == 404 || status == 204)) {
    return KOReaderSyncClient::NOT_FOUND;
  }
  if (transport == KoSyncTransport::AllocationFailed) return KOReaderSyncClient::LOW_MEMORY;
  if (status <= 0 || transport != KoSyncTransport::Completed) return KOReaderSyncClient::NETWORK_ERROR;
  if (overflowed || status < 200 || status >= 300) return KOReaderSyncClient::SERVER_ERROR;
  return KOReaderSyncClient::OK;
}
