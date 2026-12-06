#pragma once

#include "KOReaderSyncClient.h"

enum class KoSyncRequest { Other, GetProgress };

inline KOReaderSyncClient::Error koSyncResponseError(int status, bool transportOk, bool overflowed,
                                                     KoSyncRequest request = KoSyncRequest::Other) {
  // The HTTP client can surface a transport error after receiving the status.
  // These outcomes don't depend on a complete response body.
  if (status == 401) return KOReaderSyncClient::AUTH_FAILED;
  if (request == KoSyncRequest::GetProgress && (status == 404 || status == 204)) {
    return KOReaderSyncClient::NOT_FOUND;
  }
  if (status <= 0 || !transportOk) return KOReaderSyncClient::NETWORK_ERROR;
  if (overflowed || status < 200 || status >= 300) return KOReaderSyncClient::SERVER_ERROR;
  return KOReaderSyncClient::OK;
}
