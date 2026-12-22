#include <string>

#include "doctest/doctest.h"
#include "network/http/FetchFailure.h"

TEST_CASE("401 after redirect is authentication, not a protocol error") {
  using namespace http_fetch;

  const Reason reason = classify({
      .https = true,
      .admitted = true,
      .clientAllocated = true,
      .transportErr = kEspErrHttpMaxRedirect,
      .httpStatus = 401,
      .freeHeap = 65000,
      .minHeapForTls = 38000,
  });
  CHECK(reason == Reason::Authentication);
  CHECK(reasonName(reason) == std::string("authentication"));
  CHECK_FALSE(logAsError(reason));
}

TEST_CASE("heap below the TLS floor is low memory, not connect") {
  using namespace http_fetch;

  CHECK(classify({.https = true, .admitted = false, .freeHeap = 12000, .minHeapForTls = 38000}) == Reason::LowMemory);
  CHECK(classify({
            .https = true,
            .admitted = true,
            .transportErr = kEspErrHttpConnect,
            .freeHeap = 8000,
            .minHeapForTls = 38000,
        }) == Reason::LowMemory);
  CHECK_FALSE(logAsError(Reason::LowMemory));
  CHECK_FALSE(logAsError(Reason::AllocationFailure));
}

TEST_CASE("connect at healthy heap stays connect") {
  using namespace http_fetch;

  CHECK(classify({
            .https = true,
            .transportErr = kEspErrHttpConnect,
            .freeHeap = 64000,
            .minHeapForTls = 38000,
        }) == Reason::Connect);
  CHECK(logAsError(Reason::Connect));
}

TEST_CASE("incomplete body and invalid XML are distinct from fetch protocol errors") {
  using namespace http_fetch;

  CHECK(classify({.transportErr = kEspErrHttpIncompleteData, .httpStatus = 200}) == Reason::IncompleteBody);
  CHECK(classify({.httpStatus = 200, .writeOk = false}) == Reason::IncompleteBody);
  CHECK(classify({.httpStatus = 200, .overflowed = true}) == Reason::IncompleteBody);
  CHECK(classify({.httpStatus = 200, .expectedBody = 100, .receivedBody = 40}) == Reason::IncompleteBody);
  // Chunked reply cut by a stalled TLS read: no Content-Length, perform() said OK
  // (Grimmory OPDS over the Tailscale funnel, 2026-10-27 — showed "Failed to parse feed").
  CHECK(classify({.httpStatus = 200, .receivedBody = 9000, .bodyComplete = false}) == Reason::IncompleteBody);
  CHECK(classify({.httpStatus = 200, .receivedBody = 9000, .bodyComplete = true}) == Reason::Ok);
  CHECK(classifyParse(true, false, 0) == Reason::InvalidXml);
  CHECK(classifyParse(false, true, 0) == Reason::IncompleteBody);
  CHECK(classifyParse(false, true, 3) == Reason::Ok);
  CHECK(classifyParse(false, false, 0) == Reason::Ok);
}

TEST_CASE("client init failure is allocation, not connect") {
  using namespace http_fetch;

  CHECK(classify({.clientAllocated = false, .freeHeap = 40000}) == Reason::AllocationFailure);
  CHECK(classify({.transportErr = kEspErrNoMem, .httpStatus = 0}) == Reason::AllocationFailure);
}

TEST_CASE("TLS allocation errors classify as allocation failure, not connect") {
  using namespace http_fetch;

  CHECK(classify({
            .https = true,
            .transportErr = kEspErrHttpConnect,
            .freeHeap = 88000,
            .minHeapForTls = 38000,
            .mbedtlsErr = kMbedtlsErrSslAllocFailed,
        }) == Reason::AllocationFailure);

  // Exact device-log values: ESP-IDF negates mbedTLS error codes into positive
  // magnitudes (espTlsErr=0x8017 SSL setup failed, mbedtlsErr=0x7F00 SSL alloc
  // failed). Must classify as AllocationFailure and never be retried.
  CHECK(isTlsAllocationFailure(0x8017, 0x7F00));
  CHECK(isTlsAllocationFailure(0x8017, -0x7F00));
  CHECK(isTlsAllocationFailure(0, 0x2880));
  CHECK(isTlsAllocationFailure(0, -0x2880));
  CHECK(isTlsAllocationFailure(0, 0x3F80));
  CHECK(isTlsAllocationFailure(0, -0x3F80));
  CHECK(isTlsAllocationFailure(0, 0x0010));
  CHECK(isTlsAllocationFailure(0, -0x0010));
  CHECK_FALSE(isTlsAllocationFailure(0x8001, 0));
  CHECK_FALSE(isTlsAllocationFailure(0x801A, 0x2700));

  const Reason loggedReason = classify({
      .https = true,
      .transportErr = kEspErrHttpConnect,
      .freeHeap = 90072,
      .minHeapForTls = 38000,
      .espTlsErr = 0x8017,
      .mbedtlsErr = 0x7F00,
  });
  CHECK(loggedReason == Reason::AllocationFailure);
  CHECK_FALSE(shouldRetryFastConnect({
      .attempt = 0,
      .reason = loggedReason,
      .https = true,
      .httpStatus = 0,
      .receivedBody = 0,
      .espTlsErr = 0x8017,
      .mbedtlsErr = 0x7F00,
      .certFlags = 0,
      .elapsedMs = 43,
      .freeHeap = 90072,
      .minHeapForTls = 38000,
  }));
  // Even if reason were Connect, positive mbedtlsErr=0x7F00 still blocks retry.
  CHECK_FALSE(shouldRetryFastConnect({
      .attempt = 0,
      .reason = Reason::Connect,
      .https = true,
      .httpStatus = 0,
      .receivedBody = 0,
      .espTlsErr = 0x8017,
      .mbedtlsErr = 0x7F00,
      .certFlags = 0,
      .elapsedMs = 43,
      .freeHeap = 90072,
      .minHeapForTls = 38000,
  }));

  CHECK(classify({
            .https = true,
            .transportErr = kEspErrHttpConnect,
            .freeHeap = 88000,
            .minHeapForTls = 38000,
            .espTlsErr = kEspErrNoMem,
        }) == Reason::AllocationFailure);

  CHECK(classify({
            .https = true,
            .transportErr = kEspErrHttpConnect,
            .freeHeap = 88000,
            .minHeapForTls = 38000,
            .certFlags = 0x08,
        }) == Reason::TlsHandshake);
}

TEST_CASE("fast connect failure retries once and never retries auth, status, cert, OOM, or slow timeouts") {
  using namespace http_fetch;

  const ConnectRetryInput fastConnect{
      .attempt = 0,
      .reason = Reason::Connect,
      .https = true,
      .httpStatus = 0,
      .receivedBody = 0,
      .espTlsErr = 0x8004,
      .mbedtlsErr = 0,
      .certFlags = 0,
      .elapsedMs = 230,
      .freeHeap = 88268,
      .minHeapForTls = 38000,
  };
  CHECK(shouldRetryFastConnect(fastConnect));

  // Second attempt must never retry again
  auto secondAttempt = fastConnect;
  secondAttempt.attempt = 1;
  CHECK_FALSE(shouldRetryFastConnect(secondAttempt));

  // Slow timeout (> 3 s) must not retry
  auto slowTimeout = fastConnect;
  slowTimeout.elapsedMs = 15000;
  CHECK_FALSE(shouldRetryFastConnect(slowTimeout));

  // Auth / HTTP status errors must not retry
  auto authErr = fastConnect;
  authErr.reason = Reason::Authentication;
  authErr.httpStatus = 401;
  CHECK_FALSE(shouldRetryFastConnect(authErr));

  auto http500 = fastConnect;
  http500.reason = Reason::HttpStatus;
  http500.httpStatus = 500;
  CHECK_FALSE(shouldRetryFastConnect(http500));

  // Certificate error must not retry
  auto certErr = fastConnect;
  certErr.certFlags = 0x08;
  CHECK_FALSE(shouldRetryFastConnect(certErr));

  // TLS allocation failure must not retry
  auto oomErr = fastConnect;
  oomErr.mbedtlsErr = kMbedtlsErrSslAllocFailed;
  CHECK_FALSE(shouldRetryFastConnect(oomErr));

  // Low heap must not retry
  auto lowHeap = fastConnect;
  lowHeap.freeHeap = 20000;
  CHECK_FALSE(shouldRetryFastConnect(lowHeap));

  // Partial body already delivered to sink must not retry
  auto partialBody = fastConnect;
  partialBody.receivedBody = 512;
  CHECK_FALSE(shouldRetryFastConnect(partialBody));

  // Download fast DNS failure (device log: espTlsErr=0x8001, 190 ms, no body
  // bytes received) retries once on attempt 0 and stops on attempt 1 or once any
  // body byte has arrived.
  const Reason dnsReason = classify({
      .https = true,
      .transportErr = kEspErrHttpConnect,
      .freeHeap = 90072,
      .minHeapForTls = 38000,
      .espTlsErr = 0x8001,
      .mbedtlsErr = 0,
  });
  CHECK(dnsReason == Reason::Connect);

  const ConnectRetryInput dnsRetry{
      .attempt = 0,
      .reason = dnsReason,
      .https = true,
      .httpStatus = 0,
      .receivedBody = 0,
      .espTlsErr = 0x8001,
      .mbedtlsErr = 0,
      .certFlags = 0,
      .elapsedMs = 190,
      .freeHeap = 90072,
      .minHeapForTls = 38000,
  };
  CHECK(shouldRetryFastConnect(dnsRetry));

  auto dnsSecond = dnsRetry;
  dnsSecond.attempt = 1;
  CHECK_FALSE(shouldRetryFastConnect(dnsSecond));

  auto dnsWithBody = dnsRetry;
  dnsWithBody.receivedBody = 1;
  CHECK_FALSE(shouldRetryFastConnect(dnsWithBody));
}

TEST_CASE("downloadIsIncomplete handles chunked, Content-Length, and close-delimited replies") {
  using namespace http_fetch;

  // Chunked replies rely on esp_http_client_is_complete_data_received().
  CHECK_FALSE(downloadIsIncomplete(/*chunked=*/true, /*expectedBytes=*/0, /*receivedBytes=*/4096,
                                   /*clientSaysComplete=*/true));
  // Stalled chunked reply: client did not see the terminating 0-length chunk.
  CHECK(downloadIsIncomplete(/*chunked=*/true, /*expectedBytes=*/0, /*receivedBytes=*/4096,
                             /*clientSaysComplete=*/false));
  // Chunked framing takes precedence even if expectedBytes were non-zero.
  CHECK(downloadIsIncomplete(/*chunked=*/true, /*expectedBytes=*/4096, /*receivedBytes=*/4096,
                             /*clientSaysComplete=*/false));

  // Content-Length replies require an exact byte match (short or excess fails).
  CHECK_FALSE(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/1024, /*receivedBytes=*/1024,
                                   /*clientSaysComplete=*/true));
  CHECK_FALSE(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/1024, /*receivedBytes=*/1024,
                                   /*clientSaysComplete=*/false));
  CHECK(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/1024, /*receivedBytes=*/512,
                             /*clientSaysComplete=*/false));
  CHECK(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/1024, /*receivedBytes=*/512,
                             /*clientSaysComplete=*/true));
  CHECK(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/1024, /*receivedBytes=*/1200,
                             /*clientSaysComplete=*/true));

  // Close-delimited replies (neither Content-Length nor chunked): cannot be
  // verified, so esp_http_client's false completeness flag must not reject them.
  CHECK_FALSE(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/0, /*receivedBytes=*/4096,
                                   /*clientSaysComplete=*/false));
  CHECK_FALSE(downloadIsIncomplete(/*chunked=*/false, /*expectedBytes=*/0, /*receivedBytes=*/4096,
                                   /*clientSaysComplete=*/true));
}
