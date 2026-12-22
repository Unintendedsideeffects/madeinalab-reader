#include <array>

#include "HttpHeader.h"
#include "OpdsServerStore.h"
#include "core/features/KoreaderOpdsBridge.h"
#include "doctest/doctest.h"
#include "test/mock/HalStorage.h"
#include "test/mock/KoreaderSettingsMock.h"

namespace {

// We'll set static strings in the test case and use these lambdas to return them
std::string mockUsername;
std::string mockPassword;
std::string mockServerUrl;
std::array<HttpHeader, 2> mockHeaders;

std::string getMockUsername() { return mockUsername; }
std::string getMockPassword() { return mockPassword; }
std::string getMockServerUrl() { return mockServerUrl; }

void setMockHeader(size_t slot, const std::string& name, const std::string& value) {
  if (slot < mockHeaders.size()) {
    mockHeaders[slot] = {name, value};
  }
}

void resetMocks() {
  mockUsername.clear();
  mockPassword.clear();
  mockServerUrl.clear();
  mockHeaders = {};
  koreaderSettingsMock = {};
  core::test_hooks::getKoreaderUsername = nullptr;
  core::test_hooks::getKoreaderPassword = nullptr;
  core::test_hooks::getKoreaderServerUrl = nullptr;
  core::test_hooks::setKoreaderCustomHeader = nullptr;
}

void setupMocks(const std::string& user, const std::string& pass, const std::string& url) {
  mockUsername = user;
  mockPassword = pass;
  mockServerUrl = url;
  core::test_hooks::getKoreaderUsername = getMockUsername;
  core::test_hooks::getKoreaderPassword = getMockPassword;
  core::test_hooks::getKoreaderServerUrl = getMockServerUrl;
}

}  // namespace

TEST_CASE("effectiveOpdsCredentials fallback behavior") {
  // Reset/mock storage mock
  Storage.reset();
  resetMocks();

  SUBCASE("Case 1: Server has own credentials -> returned unchanged") {
    OpdsServer server{"My Server", "http://myopdsserver.com/feed.xml", "server_user", "server_pass"};

    // Even if KOReader has credentials set, server's own credentials should be prioritized
    setupMocks("ko_user", "ko_pass", "http://myopdsserver.com/api/koreader");

    auto creds = core::effectiveOpdsCredentials(server);
    CHECK(creds.username == "server_user");
    CHECK(creds.password == "server_pass");
  }

  SUBCASE("Case 2: Server credentials empty + KOReader credentials set for same host -> KOReader pair returned") {
    OpdsServer server{"My Server", "http://myopdsserver.com/feed.xml", "", ""};
    setupMocks("ko_user", "ko_pass", "http://myopdsserver.com/api/koreader");

    auto creds = core::effectiveOpdsCredentials(server);
    CHECK(creds.username == "ko_user");
    CHECK(creds.password == "ko_pass");
  }

  SUBCASE("Case 3: Server credentials empty + KOReader credentials set but different host -> empty") {
    OpdsServer server{"My Server", "http://myopdsserver.com/feed.xml", "", ""};
    setupMocks("ko_user", "ko_pass", "http://anotherhost.com/api/koreader");

    auto creds = core::effectiveOpdsCredentials(server);
    CHECK(creds.username == "");
    CHECK(creds.password == "");
  }

  SUBCASE("Case 4: Both empty -> empty") {
    OpdsServer server{"My Server", "http://myopdsserver.com/feed.xml", "", ""};
    resetMocks();

    auto creds = core::effectiveOpdsCredentials(server);
    CHECK(creds.username == "");
    CHECK(creds.password == "");
  }
}

TEST_CASE("applyOpdsServerToKoreaderSync copies custom headers") {
  Storage.reset();
  resetMocks();
  core::test_hooks::setKoreaderCustomHeader = setMockHeader;

  OpdsServer server{"My Server", "http://myopdsserver.com/feed.xml", "user", "pass"};
  server.customHeaders[0] = {"CF-Access-Client-Id", "id-token"};
  server.customHeaders[1] = {"CF-Access-Client-Secret", "secret-token"};

  const std::string syncUrl = core::applyOpdsServerToKoreaderSync(server);
  CHECK(syncUrl == "http://myopdsserver.com/api/koreader");
  CHECK(koreaderSettingsMock.url == "http://myopdsserver.com/api/koreader");
  CHECK(koreaderSettingsMock.username == "user");
  CHECK(koreaderSettingsMock.password == "pass");
  CHECK(mockHeaders[0].name == "CF-Access-Client-Id");
  CHECK(mockHeaders[0].value == "id-token");
  CHECK(mockHeaders[1].name == "CF-Access-Client-Secret");
  CHECK(mockHeaders[1].value == "secret-token");
}

TEST_CASE("applyOpdsServerToKoreaderSync uses an explicit same-origin path and trims trailing slashes") {
  resetMocks();
  core::test_hooks::setKoreaderCustomHeader = setMockHeader;

  OpdsServer server{"Catalog", "https://catalog.example/feed", "fixture-user", "fixture-password"};
  server.customHeaders[0] = {"X-Auth", "token"};

  CHECK(core::applyOpdsServerToKoreaderSync(server, "https://catalog.example/reader///") ==
        "https://catalog.example/reader");
  CHECK(koreaderSettingsMock.url == "https://catalog.example/reader");
  CHECK(koreaderSettingsMock.username == "fixture-user");
  CHECK(koreaderSettingsMock.password == "fixture-password");
  CHECK(mockHeaders[0].name == "X-Auth");
  CHECK(mockHeaders[0].value == "token");

  CHECK(core::applyOpdsServerToKoreaderSync(server, "https://CATALOG.EXAMPLE:443/sync/") ==
        "https://CATALOG.EXAMPLE:443/sync");
  CHECK(core::applyOpdsServerToKoreaderSync(server) == "https://catalog.example/api/koreader");
}

TEST_CASE("syncUrlNeedsExplicitCredentials checks scheme, host, and effective port") {
  const OpdsServer httpsServer{"Catalog", "https://catalog.example/feed", "user", "pass"};
  const OpdsServer httpServer{"Local", "http://catalog.example:8080/feed", "user", "pass"};

  CHECK_FALSE(core::syncUrlNeedsExplicitCredentials(httpsServer, ""));
  CHECK_FALSE(core::syncUrlNeedsExplicitCredentials(httpsServer, "https://catalog.example/reader"));
  CHECK_FALSE(core::syncUrlNeedsExplicitCredentials(httpsServer, "https://CATALOG.EXAMPLE:443/reader///"));
  CHECK_FALSE(core::syncUrlNeedsExplicitCredentials(httpServer, "http://catalog.example:8080/sync"));

  // Different host, port, or scheme requires explicit credentials.
  CHECK(core::syncUrlNeedsExplicitCredentials(httpsServer, "https://sync.example/reader"));
  CHECK(core::syncUrlNeedsExplicitCredentials(httpsServer, "https://catalog.example:8443/reader"));
  CHECK(core::syncUrlNeedsExplicitCredentials(httpsServer, "http://catalog.example/reader"));
  CHECK(core::syncUrlNeedsExplicitCredentials(httpServer, "http://catalog.example/sync"));
  CHECK(core::syncUrlNeedsExplicitCredentials(httpServer, "https://catalog.example:8080/sync"));
}

TEST_CASE("applyOpdsServerToKoreaderSync refuses to copy stored secrets across origins") {
  resetMocks();
  core::test_hooks::setKoreaderCustomHeader = setMockHeader;

  OpdsServer server{"Catalog", "https://catalog.example/feed", "opds-user", "opds-secret"};
  server.customHeaders[0] = {"CF-Access-Client-Id", "id-token"};
  server.customHeaders[1] = {"CF-Access-Client-Secret", "secret-token"};

  koreaderSettingsMock.url = "https://existing.example/sync";
  koreaderSettingsMock.username = "existing-user";
  koreaderSettingsMock.password = "existing-pass";
  mockHeaders[0] = {"X-Existing", "keep"};

  CHECK(core::applyOpdsServerToKoreaderSync(server, "https://sync.example/reader") == "");
  CHECK(core::applyOpdsServerToKoreaderSync(server, "https://catalog.example:8443/reader") == "");
  CHECK(core::applyOpdsServerToKoreaderSync(server, "http://catalog.example/reader") == "");

  CHECK(koreaderSettingsMock.saves == 0);
  CHECK(koreaderSettingsMock.url == "https://existing.example/sync");
  CHECK(koreaderSettingsMock.username == "existing-user");
  CHECK(koreaderSettingsMock.password == "existing-pass");
  CHECK(mockHeaders[0].name == "X-Existing");
  CHECK(mockHeaders[0].value == "keep");
}

TEST_CASE("applyOpdsServerToKoreaderSync with explicit credentials does not copy headers across origins") {
  resetMocks();
  core::test_hooks::setKoreaderCustomHeader = setMockHeader;

  OpdsServer server{"Catalog", "https://catalog.example/feed", "opds-user", "opds-secret"};
  server.customHeaders[0] = {"CF-Access-Client-Id", "id-token"};
  server.customHeaders[1] = {"CF-Access-Client-Secret", "secret-token"};

  // Pre-seed previously stored KOReader custom headers to ensure they are cleared too.
  mockHeaders[0] = {"X-Prev-Header", "prev-secret"};
  mockHeaders[1] = {"X-Prev-Header-2", "prev-secret-2"};

  const std::string syncUrl = core::applyOpdsServerToKoreaderSync(server, "https://sync.example/reader///",
                                                                  core::OpdsCredentials{"sync-user", "sync-pass"});

  CHECK(syncUrl == "https://sync.example/reader");
  CHECK(koreaderSettingsMock.saves == 1);
  CHECK(koreaderSettingsMock.url == "https://sync.example/reader");
  CHECK(koreaderSettingsMock.username == "sync-user");
  CHECK(koreaderSettingsMock.password == "sync-pass");
  CHECK(mockHeaders[0].name.empty());
  CHECK(mockHeaders[0].value.empty());
  CHECK(mockHeaders[1].name.empty());
  CHECK(mockHeaders[1].value.empty());
}
