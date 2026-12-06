#include "core/features/StackProvisioning.h"
#include "doctest/doctest.h"
#include "test/mock/KoreaderSettingsMock.h"

namespace {
constexpr char kConfig[] = R"({
  "version":1,"name":"My Library",
  "opds":{"url":"https://catalog.example/reader","username":"fixture-user","password":"fixture-password"},
  "kosync":{"url":"https://sync.example/progress/","username":"fixture-sync","password":"fixture-sync-password","matchMethod":"binary"}
})";
}

TEST_CASE("Parses a version 1 provisioning response and applies the explicit KOReader account") {
  const auto config = core::parseStackProvisioning(kConfig);
  REQUIRE(config);
  CHECK(config->opds.name == "My Library");
  CHECK(config->opds.url == "https://catalog.example/reader");
  CHECK(config->opds.username == "fixture-user");
  CHECK(config->opds.password == "fixture-password");
  REQUIRE(config->kosync);
  koreaderSettingsMock = {};
  core::applyProvisionedSync(*config->kosync);
  CHECK(koreaderSettingsMock.url == "https://sync.example/progress");
  CHECK(koreaderSettingsMock.username == "fixture-sync");
  CHECK(koreaderSettingsMock.password == "fixture-sync-password");
  CHECK(koreaderSettingsMock.matchMethod == 1);
  CHECK(koreaderSettingsMock.saves == 1);

  std::string filenameConfig = kConfig;
  filenameConfig.replace(filenameConfig.find("binary"), 6, "filename");
  const auto filename = core::parseStackProvisioning(filenameConfig);
  REQUIRE(filename);
  REQUIRE(filename->kosync);
  core::applyProvisionedSync(*filename->kosync);
  CHECK(koreaderSettingsMock.matchMethod == 0);
  CHECK(koreaderSettingsMock.saves == 2);
}

TEST_CASE("Provisioning permits an omitted sync config and rejects invalid fields before applying") {
  const auto catalogOnly = core::parseStackProvisioning(R"({
    "version":1,"name":"My Library",
    "opds":{"url":"https://catalog.example/reader","username":"fixture-user","password":"fixture-password"}
  })");
  REQUIRE(catalogOnly);
  CHECK_FALSE(catalogOnly->kosync.has_value());
  for (
      const auto* bad : {
          R"({"version":2,"name":"Catalog","opds":{"url":"https://example.test","username":"u","password":"p"}})",
          R"({"version":"1","name":"Catalog","opds":{"url":"https://example.test","username":"u","password":"p"}})",
          R"({"version":1,"name":"Catalog","opds":{"url":"http://example.test","username":"u","password":"p"}})",
          R"({"version":1,"name":"Catalog","opds":{"url":"https:///path","username":"u","password":"p"}})",
          R"({"version":1,"name":"Catalog","opds":{"url":"https://u:p@example.test","username":"u","password":"p"}})",
          R"({"version":1,"name":"Catalog","opds":{"url":"https://example.test","username":"u"}})",
          R"({"version":1,"opds":{"url":"https://example.test","username":"u","password":"p"}})",
          R"({"version":1,"name":"Catalog","opds":{"url":"https://example.test","username":"u","password":"p"},"kosync":null})",
          R"({"version":1,"name":"Catalog","opds":{"url":"https://example.test","username":"u","password":"p"},"kosync":{"url":"http://example.test","username":"u","password":"p","matchMethod":"binary"}})",
          R"({"version":1,"name":"Catalog","opds":{"url":"https://example.test","username":"u","password":"p"},"kosync":{"url":"https://example.test","username":"u","password":"p","matchMethod":"unknown"}})",
      }) {
    CAPTURE(bad);
    CHECK_FALSE(core::parseStackProvisioning(bad).has_value());
  }
  CHECK_FALSE(core::parseStackProvisioning(std::string(core::kProvisioningBodyLimit + 1, ' ')).has_value());
}

TEST_CASE("Provisioning saves a new catalog and updates it in place by URL or name") {
  Storage.reset();
  auto& store = OPDS_STORE;
  while (store.getCount() > 0) store.removeServer(0);
  OpdsServer server{"Fixture", "https://catalog.example/reader/", "fixture-user", "fixture-password"};
  server.downloadFolder = "/Books";
  REQUIRE(core::upsertProvisionedOpds(store, server));
  REQUIRE(store.getCount() == 1);

  server.name = "Renamed";
  server.url = "https://catalog.example/reader";
  server.password = "fixture-replacement";
  server.downloadFolder.clear();
  REQUIRE(core::upsertProvisionedOpds(store, server));
  REQUIRE(store.loadFromFile());
  REQUIRE(store.getCount() == 1);
  CHECK(store.getServer(0)->name == "Renamed");
  CHECK(store.getServer(0)->password == "fixture-replacement");
  CHECK(store.getServer(0)->downloadFolder == "/Books");

  server.url = "https://catalog.example/new";
  REQUIRE(core::upsertProvisionedOpds(store, server));
  REQUIRE(store.loadFromFile());
  REQUIRE(store.getCount() == 1);
  CHECK(store.getServer(0)->url == server.url);
  REQUIRE(store.removeServer(0));
}
