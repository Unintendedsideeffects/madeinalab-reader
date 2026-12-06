#include "KOReaderResponsePolicy.h"
#include "doctest/doctest.h"

TEST_CASE("KOReader progress reads recognize useful HTTP statuses despite a transport error") {
  using Client = KOReaderSyncClient;
  const auto get = KoSyncRequest::GetProgress;
  CHECK(koSyncResponseError(404, false, false, get) == Client::NOT_FOUND);
  CHECK(koSyncResponseError(204, false, false, get) == Client::NOT_FOUND);
  CHECK(koSyncResponseError(401, false, false, get) == Client::AUTH_FAILED);
  CHECK(koSyncResponseError(0, false, false, get) == Client::NETWORK_ERROR);
  CHECK(koSyncResponseError(200, false, false, get) == Client::NETWORK_ERROR);
  CHECK(koSyncResponseError(200, true, true, get) == Client::SERVER_ERROR);
  CHECK(koSyncResponseError(200, true, false, get) == Client::OK);
}

TEST_CASE("KOReader authentication and writes preserve auth failures and completed responses") {
  using Client = KOReaderSyncClient;
  CHECK(koSyncResponseError(401, false, false) == Client::AUTH_FAILED);
  CHECK(koSyncResponseError(404, true, false) == Client::SERVER_ERROR);
  CHECK(koSyncResponseError(204, true, false) == Client::OK);
  CHECK(koSyncResponseError(204, false, false) == Client::NETWORK_ERROR);
  CHECK(koSyncResponseError(0, true, false) == Client::NETWORK_ERROR);
}
