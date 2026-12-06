#include "KOReaderResponsePolicy.h"
#include "doctest/doctest.h"

TEST_CASE("KOReader progress reads recognize useful HTTP statuses despite a transport error") {
  using Client = KOReaderSyncClient;
  const auto get = KoSyncRequest::GetProgress;
  CHECK(koSyncResponseError(404, KoSyncTransport::Failed, false, get) == Client::NOT_FOUND);
  CHECK(koSyncResponseError(204, KoSyncTransport::Failed, false, get) == Client::NOT_FOUND);
  CHECK(koSyncResponseError(401, KoSyncTransport::Failed, false, get) == Client::AUTH_FAILED);
  CHECK(koSyncResponseError(0, KoSyncTransport::Failed, false, get) == Client::NETWORK_ERROR);
  CHECK(koSyncResponseError(200, KoSyncTransport::Failed, false, get) == Client::NETWORK_ERROR);
  CHECK(koSyncResponseError(200, KoSyncTransport::Completed, true, get) == Client::SERVER_ERROR);
  CHECK(koSyncResponseError(200, KoSyncTransport::Completed, false, get) == Client::OK);
}

TEST_CASE("KOReader authentication and writes preserve auth failures and completed responses") {
  using Client = KOReaderSyncClient;
  CHECK(koSyncResponseError(401, KoSyncTransport::Failed, false) == Client::AUTH_FAILED);
  CHECK(koSyncResponseError(404, KoSyncTransport::Completed, false) == Client::SERVER_ERROR);
  CHECK(koSyncResponseError(204, KoSyncTransport::Completed, false) == Client::OK);
  CHECK(koSyncResponseError(204, KoSyncTransport::Failed, false) == Client::NETWORK_ERROR);
  CHECK(koSyncResponseError(0, KoSyncTransport::Completed, false) == Client::NETWORK_ERROR);
}

TEST_CASE("KOReader reports transport allocation failure without losing definitive HTTP outcomes") {
  using Client = KOReaderSyncClient;
  const auto alloc = KoSyncTransport::AllocationFailed;
  CHECK(koSyncResponseError(0, alloc, false) == Client::LOW_MEMORY);
  CHECK(koSyncResponseError(200, alloc, false, KoSyncRequest::GetProgress) == Client::LOW_MEMORY);
  CHECK(koSyncResponseError(401, alloc, false) == Client::AUTH_FAILED);
  CHECK(koSyncResponseError(404, alloc, false, KoSyncRequest::GetProgress) == Client::NOT_FOUND);
}

TEST_CASE("KOReader recognizes allocation codes as recorded by the TLS tracker") {
  CHECK(koSyncTlsAllocationFailed(0x7F00));
  CHECK(koSyncTlsAllocationFailed(-0x7F00));
  CHECK(koSyncTlsAllocationFailed(0x2880));
  CHECK_FALSE(koSyncTlsAllocationFailed(0));
  CHECK_FALSE(koSyncTlsAllocationFailed(0x7680));
}
