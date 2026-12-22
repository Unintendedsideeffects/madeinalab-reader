#include <cstring>
#include <string>
#include <vector>

#include "ReleaseListParser.h"
#include "doctest/doctest.h"
#include "network/ota/OtaReleaseOrder.h"

namespace {

constexpr const char* kDigestA = "sha256:1111111111111111111111111111111111111111111111111111111111111111";
constexpr const char* kDigestB = "sha256:2222222222222222222222222222222222222222222222222222222222222222";
constexpr const char* kDigestC = "sha256:3333333333333333333333333333333333333333333333333333333333333333";
constexpr const char* kDigestD = "sha256:4444444444444444444444444444444444444444444444444444444444444444";

void feedAll(ReleaseListParser& parser, const std::string& json) { parser.feed(json.c_str(), json.size()); }

std::string makeAsset(const std::string& name, size_t size, const std::string& digestField, const std::string& url,
                      const std::string& updatedAt) {
  std::string s = R"({"name":")" + name + R"(","size":)" + std::to_string(size) +
                  R"(,"uploader":{"login":"github-actions","name":"ignored-uploader","id":42},)";
  if (!digestField.empty()) {
    s += digestField;
    s += ",";
  }
  s += R"("updated_at":")" + updatedAt + R"(","browser_download_url":")" + url + R"("})";
  return s;
}

}  // namespace

TEST_CASE("ReleaseListParser parses today's real shape: nightly with no firmware and latest with duplicates") {
  const std::string json =
      std::string("[") +
      // Nightly release with only bootloader.bin and partitions.bin
      R"({"tag_name":"nightly","name":"1.4.1-nightly+20261222","draft":false,"prerelease":true,)"
      R"("published_at":"2026-01-01T00:00:00Z","author":{"login":"bot","name":"wrong-author"},)"
      R"("assets":[)" +
      makeAsset("bootloader.bin", 16384, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/nightly/bootloader.bin", "2026-12-22T03:00:00Z") +
      "," +
      makeAsset("partitions.bin", 3072, std::string(R"("digest":")") + kDigestB + "\"",
                "https://example.invalid/nightly/partitions.bin", "2026-12-22T03:00:00Z") +
      R"(]},)" +
      // Latest release with standard + full + lean + duplicates + partitions
      R"({"tag_name":"latest","name":"1.4.1-dev+8542","draft":false,"prerelease":true,)"
      R"("published_at":"2026-02-01T00:00:00Z","body":"Rolling release notes",)"
      R"("assets":[)" +
      makeAsset("madeinalab.bin", 3900000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/latest/madeinalab.bin", "2026-12-22T10:00:00Z") +
      "," +
      makeAsset("crosspoint-standard.bin", 3900000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/latest/crosspoint-standard.bin", "2026-12-22T10:00:00Z") +
      "," +
      makeAsset("crosspoint-lean-reset.bin", 2600000, std::string(R"("digest":")") + kDigestB + "\"",
                "https://example.invalid/latest/crosspoint-lean-reset.bin", "2026-12-22T10:00:00Z") +
      "," +
      makeAsset("crosspoint-full-reset.bin", 4200000, std::string(R"("digest":")") + kDigestC + "\"",
                "https://example.invalid/latest/crosspoint-full-reset.bin", "2026-12-22T10:00:00Z") +
      "," +
      makeAsset("crosspoint-partitions.bin", 3072, std::string(R"("digest":")") + kDigestD + "\"",
                "https://example.invalid/latest/crosspoint-partitions.bin", "2026-12-22T10:00:00Z") +
      "," +
      makeAsset("firmware-20261222-39072d6.bin", 3900000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/latest/firmware-20261222-39072d6.bin", "2026-12-22T10:05:00Z") +
      "," +
      makeAsset("crosspoint-full.bin", 4200000, std::string(R"("digest":")") + kDigestB + "\"",
                "https://example.invalid/latest/crosspoint-full.bin", "2026-12-22T10:06:00Z") +
      "," +
      makeAsset("crosspoint-lean.bin", 2600000, std::string(R"("digest":")") + kDigestC + "\"",
                "https://example.invalid/latest/crosspoint-lean.bin", "2026-12-22T10:07:00Z") +
      R"(]}])";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  CHECK_FALSE(parser.isTruncated());
  REQUIRE(parser.getEntryCount() == 3u);

  const auto& e0 = parser.getEntry(0);
  CHECK(std::string(e0.tagName) == "latest");
  CHECK(std::string(e0.version()) == "1.4.1-dev+8542");
  CHECK(e0.variant == ReleaseVariant::Standard);
  CHECK(e0.prerelease);
  CHECK(e0.size == 3900000u);
  CHECK(std::string(e0.digest) == kDigestA);
  CHECK(std::string(e0.updatedAt) == "2026-12-22T10:05:00Z");
  CHECK(std::string(e0.downloadUrl) == "https://example.invalid/latest/firmware-20261222-39072d6.bin");

  const auto& e1 = parser.getEntry(1);
  CHECK(e1.variant == ReleaseVariant::Full);
  CHECK(std::string(e1.digest) == kDigestB);
  CHECK(std::string(e1.updatedAt) == "2026-12-22T10:06:00Z");

  const auto& e2 = parser.getEntry(2);
  CHECK(e2.variant == ReleaseVariant::Lean);
  CHECK(std::string(e2.digest) == kDigestC);
  CHECK(std::string(e2.updatedAt) == "2026-12-22T10:07:00Z");
}

TEST_CASE("ReleaseListParser parses a future stable release and skips drafts") {
  const std::string json =
      std::string("[") + R"({"tag_name":"v1.5.0","name":"1.5.0","draft":false,"prerelease":false,"assets":[)" +
      makeAsset("firmware-20270115-abcdef1.bin", 3700000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/v1.5.0/firmware-20270115-abcdef1.bin", "2027-01-15T09:30:00Z") +
      R"(]},)" +
      // Draft with draft flag AFTER assets
      R"({"assets":[)" +
      makeAsset("firmware-20270116-1234567.bin", 3700000, std::string(R"("digest":")") + kDigestB + "\"",
                "https://example.invalid/draft/firmware-20270116-1234567.bin", "2027-01-16T09:30:00Z") +
      R"(],"tag_name":"v1.6.0-draft","name":"1.6.0","prerelease":false,"draft":true}])";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  REQUIRE(parser.getEntryCount() == 1u);
  CHECK(std::string(parser.getEntry(0).tagName) == "v1.5.0");
  CHECK(std::string(parser.getEntry(0).version()) == "1.5.0");
  CHECK_FALSE(parser.getEntry(0).prerelease);
}

TEST_CASE("ReleaseListParser handles assets before tag_name and arbitrary key order") {
  const std::string json = std::string(R"([{"assets":[{"browser_download_url":"https://example.invalid/a.bin",)") +
                           R"("updated_at":"2026-12-20T01:02:03Z","digest":")" + kDigestA + R"(",)" +
                           R"("size":1234567,"name":"firmware-20261220-deadbee.bin"}],)" +
                           R"("prerelease":true,"draft":false,"name":"1.4.1-nightly+20261220","tag_name":"nightly"}])";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  REQUIRE(parser.getEntryCount() == 1u);
  const auto& e = parser.getEntry(0);
  CHECK(std::string(e.tagName) == "nightly");
  CHECK(std::string(e.releaseName) == "1.4.1-nightly+20261220");
  CHECK(std::string(e.version()) == "1.4.1-nightly+20261220");
  CHECK(e.prerelease);
  CHECK(e.size == 1234567u);
  CHECK(std::string(e.digest) == kDigestA);
  CHECK(std::string(e.updatedAt) == "2026-12-20T01:02:03Z");
}

TEST_CASE("ReleaseListParser survives every chunk split position on a small reply") {
  const std::string json =
      std::string(R"([{"tag_name":"latest","name":"1.4.1-dev+100","draft":false,"prerelease":true,"assets":[)") +
      makeAsset("firmware-20261222-39072d6.bin", 2048000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/fw.bin", "2026-12-22T05:00:00Z") +
      R"(]}])";

  for (size_t split = 0; split <= json.size(); ++split) {
    ReleaseListParser parser;
    parser.feed(json.c_str(), split);
    parser.feed(json.c_str() + split, json.size() - split);

    REQUIRE_FALSE(parser.hasError());
    REQUIRE(parser.isComplete());
    REQUIRE(parser.getEntryCount() == 1u);
    CHECK(std::string(parser.getEntry(0).tagName) == "latest");
    CHECK(std::string(parser.getEntry(0).version()) == "1.4.1-dev+100");
    CHECK(std::string(parser.getEntry(0).digest) == kDigestA);
    CHECK(std::string(parser.getEntry(0).downloadUrl) == "https://example.invalid/fw.bin");
    CHECK(std::string(parser.getEntry(0).updatedAt) == "2026-12-22T05:00:00Z");
    CHECK(parser.getEntry(0).size == 2048000u);
  }
}

TEST_CASE(
    "ReleaseListParser skips missing, null, or non-sha256 digests and never leaks digest across assets or releases") {
  const std::string json =
      std::string("[") + R"({"tag_name":"r1","name":"1.4.1","draft":false,"prerelease":false,"assets":[)" +
      // Valid asset with digest A
      makeAsset("firmware-20261222-aaaaaaa.bin", 1000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/r1/std.bin", "2026-12-22T01:00:00Z") +
      "," +
      // Sibling asset with missing digest (must NOT inherit kDigestA)
      makeAsset("crosspoint-full.bin", 2000, "", "https://example.invalid/r1/full.bin", "2026-12-22T01:00:00Z") + "," +
      // Sibling asset with null digest
      makeAsset("crosspoint-lean.bin", 3000, R"("digest":null)", "https://example.invalid/r1/lean.bin",
                "2026-12-22T01:00:00Z") +
      "," +
      // Sibling asset with md5 digest (must be skipped)
      makeAsset("crosspoint-full.bin", 4000, R"("digest":"md5:0123456789abcdef0123456789abcdef")",
                "https://example.invalid/r1/full-md5.bin", "2026-12-22T01:00:00Z") +
      R"(]},)" +
      // Second release whose asset has no digest (must NOT inherit from r1)
      R"({"tag_name":"r2","name":"1.4.2","draft":false,"prerelease":false,"assets":[)" +
      makeAsset("firmware-20261223-bbbbbbb.bin", 1000, "", "https://example.invalid/r2/std.bin",
                "2026-12-23T01:00:00Z") +
      R"(]}])";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  REQUIRE(parser.getEntryCount() == 1u);
  CHECK(std::string(parser.getEntry(0).tagName) == "r1");
  CHECK(parser.getEntry(0).variant == ReleaseVariant::Standard);
  CHECK(std::string(parser.getEntry(0).digest) == kDigestA);
}

TEST_CASE("ReleaseListParser ignores long release notes and nested objects") {
  std::string longBody = "Intro notes with {braces} and [brackets] and \\\"tag_name\\\":\\\"fake\\\" ";
  longBody.append(2500, 'x');

  const std::string json =
      std::string(R"([{"tag_name":"v1.4.1","name":"1.4.1","draft":false,"prerelease":false,)") + R"("body":")" +
      longBody + R"(",)" +
      R"("author":{"login":"dev","name":"fake-release-name","tag_name":"fake-tag","nested":{"a":[1,2,3]}},)" +
      R"("reactions":{"url":"https://example.invalid/reactions","total_count":5},)" + R"("assets":[)" +
      makeAsset("firmware-20261222-39072d6.bin", 3100000, std::string(R"("digest":")") + kDigestA + "\"",
                "https://example.invalid/v1.4.1/firmware-20261222-39072d6.bin", "2026-12-22T04:00:00Z") +
      R"(]}])";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  REQUIRE(parser.getEntryCount() == 1u);
  CHECK(std::string(parser.getEntry(0).tagName) == "v1.4.1");
  CHECK(std::string(parser.getEntry(0).version()) == "1.4.1");
}

TEST_CASE("ReleaseListParser rejects oversized URL or names without cutting them") {
  const std::string overUrl300 = "https://example.invalid/" + std::string(280, 'a') + ".bin";
  const std::string overUrl600 = "https://example.invalid/" + std::string(600, 'b') + ".bin";
  const std::string overAssetName = "firmware-20261222-" + std::string(80, 'a') + ".bin";
  const std::string overReleaseName(ReleaseAssetEntry::RELEASE_NAME_BUF_SIZE, 'n');
  const std::string overReleaseName600(600, 'm');

  const std::string json =
      std::string("[") +
      // Release 1: valid release with 3 oversized assets + 1 valid asset
      R"({"tag_name":"latest","name":"1.4.1-dev+50","draft":false,"prerelease":true,"assets":[)" +
      makeAsset("crosspoint-full.bin", 1000, std::string(R"("digest":")") + kDigestA + "\"", overUrl300,
                "2026-12-22T01:00:00Z") +
      "," +
      makeAsset("crosspoint-lean.bin", 1000, std::string(R"("digest":")") + kDigestA + "\"", overUrl600,
                "2026-12-22T01:00:00Z") +
      "," +
      makeAsset(overAssetName, 1000, std::string(R"("digest":")") + kDigestA + "\"", "https://example.invalid/ok.bin",
                "2026-12-22T01:00:00Z") +
      "," +
      makeAsset("firmware-20261222-1234567.bin", 12345, std::string(R"("digest":")") + kDigestB + "\"",
                "https://example.invalid/good.bin", "2026-12-22T02:00:00Z") +
      R"(]},)" +
      // Release 2: oversized release name (>= RELEASE_NAME_BUF_SIZE) -> whole release rejected
      R"({"tag_name":"bad1","name":")" + overReleaseName + R"(","draft":false,"prerelease":false,"assets":[)" +
      makeAsset("crosspoint-full.bin", 1000, std::string(R"("digest":")") + kDigestC + "\"",
                "https://example.invalid/bad1.bin", "2026-12-22T03:00:00Z") +
      R"(]},)" +
      // Release 3: oversized release name (> 512, overflows StreamingJsonParser tokenBuf) -> whole release rejected
      R"({"tag_name":"bad2","name":")" + overReleaseName600 + R"(","draft":false,"prerelease":false,"assets":[)" +
      makeAsset("crosspoint-lean.bin", 1000, std::string(R"("digest":")") + kDigestD + "\"",
                "https://example.invalid/bad2.bin", "2026-12-22T04:00:00Z") +
      R"(]}])";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  REQUIRE(parser.getEntryCount() == 1u);
  CHECK(std::string(parser.getEntry(0).downloadUrl) == "https://example.invalid/good.bin");
  CHECK(std::string(parser.getEntry(0).tagName) == "latest");
}

TEST_CASE("ReleaseListParser enforces exact buffer boundaries for tag, asset name, and URL") {
  const auto makeSingleRelease = [](const std::string& tag, const std::string& assetName, const std::string& url) {
    return std::string(R"([{"tag_name":")") + tag + R"(","name":"1.4.1-dev+1","draft":false,"prerelease":true,)" +
           R"("assets":[)" +
           makeAsset(assetName, 1024, std::string(R"("digest":")") + kDigestA + "\"", url, "2026-12-22T01:00:00Z") +
           R"(]}])";
  };

  SUBCASE("tag_name exact max accepted, one more rejected") {
    const std::string maxTag(ReleaseAssetEntry::TAG_BUF_SIZE - 1, 't');
    const std::string overTag(ReleaseAssetEntry::TAG_BUF_SIZE, 't');

    ReleaseListParser accepted;
    feedAll(accepted, makeSingleRelease(maxTag, "crosspoint-full.bin", "https://example.invalid/fw.bin"));
    CHECK_FALSE(accepted.hasError());
    CHECK(accepted.isComplete());
    REQUIRE(accepted.getEntryCount() == 1u);
    CHECK(std::string(accepted.getEntry(0).tagName) == maxTag);

    ReleaseListParser rejected;
    feedAll(rejected, makeSingleRelease(overTag, "crosspoint-full.bin", "https://example.invalid/fw.bin"));
    CHECK_FALSE(rejected.hasError());
    CHECK(rejected.isComplete());
    CHECK(rejected.getEntryCount() == 0u);
  }

  SUBCASE("asset name exact max accepted, one more rejected") {
    constexpr const char* kPrefix = "firmware-20261222-";
    constexpr const char* kSuffix = ".bin";
    const size_t overhead = std::strlen(kPrefix) + std::strlen(kSuffix);
    const std::string maxAsset =
        std::string(kPrefix) + std::string(ReleaseAssetEntry::ASSET_NAME_BUF_SIZE - 1 - overhead, 'a') + kSuffix;
    const std::string overAsset =
        std::string(kPrefix) + std::string(ReleaseAssetEntry::ASSET_NAME_BUF_SIZE - overhead, 'a') + kSuffix;
    REQUIRE(maxAsset.size() == ReleaseAssetEntry::ASSET_NAME_BUF_SIZE - 1);
    REQUIRE(overAsset.size() == ReleaseAssetEntry::ASSET_NAME_BUF_SIZE);

    ReleaseListParser accepted;
    feedAll(accepted, makeSingleRelease("latest", maxAsset, "https://example.invalid/fw.bin"));
    CHECK_FALSE(accepted.hasError());
    CHECK(accepted.isComplete());
    REQUIRE(accepted.getEntryCount() == 1u);
    CHECK(accepted.getEntry(0).variant == ReleaseVariant::Standard);
    CHECK(std::string(accepted.getEntry(0).assetName) == maxAsset);

    ReleaseListParser rejected;
    feedAll(rejected, makeSingleRelease("latest", overAsset, "https://example.invalid/fw.bin"));
    CHECK_FALSE(rejected.hasError());
    CHECK(rejected.isComplete());
    CHECK(rejected.getEntryCount() == 0u);
  }

  SUBCASE("URL exact max accepted, one more rejected") {
    constexpr const char* kPrefix = "https://example.invalid/";
    constexpr const char* kSuffix = ".bin";
    const size_t overhead = std::strlen(kPrefix) + std::strlen(kSuffix);
    const std::string maxUrl =
        std::string(kPrefix) + std::string(ReleaseAssetEntry::URL_BUF_SIZE - 1 - overhead, 'u') + kSuffix;
    const std::string overUrl =
        std::string(kPrefix) + std::string(ReleaseAssetEntry::URL_BUF_SIZE - overhead, 'u') + kSuffix;
    REQUIRE(maxUrl.size() == ReleaseAssetEntry::URL_BUF_SIZE - 1);
    REQUIRE(overUrl.size() == ReleaseAssetEntry::URL_BUF_SIZE);

    ReleaseListParser accepted;
    feedAll(accepted, makeSingleRelease("latest", "crosspoint-full.bin", maxUrl));
    CHECK_FALSE(accepted.hasError());
    CHECK(accepted.isComplete());
    REQUIRE(accepted.getEntryCount() == 1u);
    CHECK(std::string(accepted.getEntry(0).downloadUrl) == maxUrl);

    ReleaseListParser rejected;
    feedAll(rejected, makeSingleRelease("latest", "crosspoint-full.bin", overUrl));
    CHECK_FALSE(rejected.hasError());
    CHECK(rejected.isComplete());
    CHECK(rejected.getEntryCount() == 0u);
  }
}

TEST_CASE("ReleaseListParser caps entries at 16 and reports truncation") {
  std::string json = "[";
  for (int i = 0; i < 20; ++i) {
    if (i > 0) json += ",";
    const std::string tag = "v1.0." + std::to_string(i);
    json +=
        "{\"tag_name\":\"" + tag + "\",\"name\":\"1.0." + std::to_string(i) +
        "\",\"draft\":false,\"prerelease\":false,\"assets\":[" +
        makeAsset("crosspoint-full.bin", static_cast<size_t>(1000 + i), std::string("\"digest\":\"") + kDigestA + "\"",
                  "https://example.invalid/" + tag + "/crosspoint-full.bin", "2026-12-22T00:00:00Z") +
        "]}";
  }
  json += "]";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  CHECK(parser.isTruncated());
  CHECK(parser.getEntryCount() == ReleaseListParser::MAX_ENTRIES);
  CHECK(std::string(parser.getEntry(0).tagName) == "v1.0.0");
  CHECK(std::string(parser.getEntry(15).tagName) == "v1.0.15");
}

TEST_CASE("ReleaseListParser does not report truncation when extra entries are only in a draft release") {
  std::string json = "[";
  for (int i = 0; i < 16; ++i) {
    if (i > 0) json += ",";
    const std::string tag = "v1.0." + std::to_string(i);
    json += "{\"tag_name\":\"" + tag + "\",\"name\":\"1.0." + std::to_string(i) +
            "\",\"draft\":false,\"prerelease\":false,\"assets\":[" +
            makeAsset("crosspoint-full.bin", 1000, std::string("\"digest\":\"") + kDigestA + "\"",
                      "https://example.invalid/" + tag + "/crosspoint-full.bin", "2026-12-22T00:00:00Z") +
            "]}";
  }
  json += ",{\"assets\":[" +
          makeAsset("crosspoint-lean.bin", 1000, std::string("\"digest\":\"") + kDigestA + "\"",
                    "https://example.invalid/draft/crosspoint-lean.bin", "2026-12-22T00:00:00Z") +
          "],\"tag_name\":\"draft-17\",\"name\":\"1.0.17\",\"draft\":true,\"prerelease\":false}]";

  ReleaseListParser parser;
  feedAll(parser, json);

  CHECK_FALSE(parser.hasError());
  CHECK(parser.isComplete());
  CHECK_FALSE(parser.isTruncated());
  CHECK(parser.getEntryCount() == 16u);
}

TEST_CASE("ReleaseListParser handles empty array, truncated reply, and error object") {
  SUBCASE("Empty array") {
    ReleaseListParser parser;
    feedAll(parser, "[]");
    CHECK_FALSE(parser.hasError());
    CHECK(parser.isComplete());
    CHECK_FALSE(parser.isTruncated());
    CHECK(parser.getEntryCount() == 0u);
  }

  SUBCASE("Truncated reply mid-stream") {
    const std::string partial =
        R"([{"tag_name":"latest","name":"1.4.1-dev+1","draft":false,"assets":[{"name":"crosspoint-full.bin")";
    ReleaseListParser parser;
    feedAll(parser, partial);
    CHECK_FALSE(parser.isComplete());
  }

  SUBCASE("Error object instead of array") {
    const std::string errObj =
        R"({"message":"API rate limit exceeded for 1.2.3.4","documentation_url":"https://docs.github.com/rest"})";
    ReleaseListParser parser;
    feedAll(parser, errObj);
    CHECK(parser.hasError());
    CHECK_FALSE(parser.isComplete());
    CHECK(parser.getEntryCount() == 0u);
  }

  SUBCASE("Reset clears previous state") {
    ReleaseListParser parser;
    feedAll(parser, R"({"message":"bad"})");
    REQUIRE(parser.hasError());
    parser.reset();
    CHECK_FALSE(parser.hasError());
    CHECK_FALSE(parser.isComplete());
    feedAll(parser, "[]");
    CHECK_FALSE(parser.hasError());
    CHECK(parser.isComplete());
  }
}

TEST_CASE("Pure release list sorting orders newest updated_at first with deterministic variant tie-breaking") {
  struct TestItem {
    std::string tagName;
    std::string version;
    std::string assetName;
    std::string updatedAt;
    ReleaseVariant variant;
    bool installable;
  };

  std::vector<TestItem> items = {
      {"v1.4.0", "1.4.0", "firmware-20261001-aaaaaaa.bin", "2026-10-01T12:00:00Z", ReleaseVariant::Standard, true},
      {"latest", "1.4.1-dev+8542", "crosspoint-lean.bin", "2026-12-22T10:00:00Z", ReleaseVariant::Lean, true},
      {"latest", "1.4.1-dev+8542", "crosspoint-full.bin", "2026-12-22T10:00:00Z", ReleaseVariant::Full, true},
      {"latest", "1.4.1-dev+8542", "firmware-20261222-39072d6.bin", "2026-12-22T10:00:00Z", ReleaseVariant::Standard,
       true},
      {"legacy", "legacy", "firmware-20260101-1111111.bin", "", ReleaseVariant::Standard, true},
      {"nightly", "1.4.1-nightly+20261221", "firmware-20261221-bbbbbbb.bin", "2026-12-21T03:00:00Z",
       ReleaseVariant::Standard, true},
  };

  ota_release::sortByUpdatedAtDesc(items);

  REQUIRE(items.size() == 6u);
  CHECK(items[0].variant == ReleaseVariant::Standard);
  CHECK(items[0].tagName == "latest");
  CHECK(items[1].variant == ReleaseVariant::Full);
  CHECK(items[1].tagName == "latest");
  CHECK(items[2].variant == ReleaseVariant::Lean);
  CHECK(items[2].tagName == "latest");
  CHECK(items[3].tagName == "nightly");
  CHECK(items[4].tagName == "v1.4.0");
  CHECK(items[5].tagName == "legacy");  // empty updated_at sorts last
}

TEST_CASE("Pure older/same/newer comparison handles canonical versions, profiles, and cross-channel builds") {
  using ota_release::compareToInstalled;
  using ota_release::VersionRelation;

  // Same version, exact and with profile suffix
  CHECK(compareToInstalled("1.4.1-dev+8542", "1.4.1-dev+8542") == VersionRelation::Same);
  CHECK(compareToInstalled("1.4.1-dev+8542", "1.4.1-dev+8542-full") == VersionRelation::Same);
  CHECK(compareToInstalled("1.4.1-dev+8542", "1.4.1-dev+8542-sim") == VersionRelation::Same);
  CHECK(compareToInstalled("1.4.1", "1.4.1") == VersionRelation::Same);

  // Newer
  CHECK(compareToInstalled("1.4.1-dev+8543", "1.4.1-dev+8542") == VersionRelation::Newer);
  CHECK(compareToInstalled("1.4.1", "1.4.1-dev+8542") == VersionRelation::Newer);
  CHECK(compareToInstalled("1.4.1-rc+1", "1.4.1-dev+9999") == VersionRelation::Newer);
  CHECK(compareToInstalled("1.5.0", "1.4.1") == VersionRelation::Newer);

  // Older
  CHECK(compareToInstalled("1.4.1-dev+8541", "1.4.1-dev+8542") == VersionRelation::Older);
  CHECK(compareToInstalled("1.4.0", "1.4.1-dev+1") == VersionRelation::Older);
  CHECK(compareToInstalled("1.4.1-dev+9999", "1.4.1") == VersionRelation::Older);
  CHECK(compareToInstalled("1.4.1-nightly+20261221", "1.4.1-nightly+20261222") == VersionRelation::Older);

  // Cross-channel same core (dev vs nightly have incomparable build IDs -> Unknown, never falsely Same)
  CHECK(compareToInstalled("1.4.1-nightly+20261222", "1.4.1-dev+8542") == VersionRelation::Unknown);
  CHECK(compareToInstalled("1.4.1-dev+8542", "1.4.1-nightly+20261222") == VersionRelation::Unknown);

  // Malformed / empty
  CHECK(compareToInstalled("20260726", "1.4.1-dev+8542") == VersionRelation::Unknown);
  CHECK(compareToInstalled("", "1.4.1") == VersionRelation::Unknown);
  CHECK(compareToInstalled("legacy-tag", "legacy-tag") == VersionRelation::Same);
}

TEST_CASE("isInstalledBuild matches only the variant corresponding to the installed profile suffix") {
  using ota_release::isInstalledBuild;

  constexpr const char* kCandidate = "1.4.1-dev+8542";

  auto checkMatches = [&](const char* installed, bool expectStd, bool expectFull, bool expectLean) {
    CAPTURE(installed);
    CHECK(isInstalledBuild(kCandidate, ReleaseVariant::Standard, installed) == expectStd);
    CHECK(isInstalledBuild(kCandidate, ReleaseVariant::Full, installed) == expectFull);
    CHECK(isInstalledBuild(kCandidate, ReleaseVariant::Lean, installed) == expectLean);
  };

  // Exactly one match for none / standard / full / lean
  checkMatches("1.4.1-dev+8542", true, false, false);
  checkMatches("1.4.1-dev+8542-standard", true, false, false);
  checkMatches("1.4.1-dev+8542-full", false, true, false);
  checkMatches("1.4.1-dev+8542-lean", false, false, true);

  // No variant matches for slim / custom / sim / other custom profiles
  checkMatches("1.4.1-dev+8542-slim", false, false, false);
  checkMatches("1.4.1-dev+8542-custom", false, false, false);
  checkMatches("1.4.1-dev+8542-sim", false, false, false);
  checkMatches("1.4.1-dev+8542-full_overrides", false, false, false);

  // Different build number matches none
  checkMatches("1.4.1-dev+8541", false, false, false);
  checkMatches("1.4.1-dev+8543-full", false, false, false);

  // Bare stable release maps to Standard only
  CHECK(isInstalledBuild("1.4.1", ReleaseVariant::Standard, "1.4.1"));
  CHECK_FALSE(isInstalledBuild("1.4.1", ReleaseVariant::Full, "1.4.1"));
  CHECK_FALSE(isInstalledBuild("1.4.1", ReleaseVariant::Lean, "1.4.1"));

  // Non-canonical identical string does not match any variant
  CHECK_FALSE(isInstalledBuild("legacy-tag", ReleaseVariant::Standard, "legacy-tag"));
  CHECK_FALSE(isInstalledBuild("legacy-tag", ReleaseVariant::Full, "legacy-tag"));
  CHECK_FALSE(isInstalledBuild("legacy-tag", ReleaseVariant::Lean, "legacy-tag"));
}

TEST_CASE("Pure newest-installable selection skips oversized entries and picks highest canonical version") {
  struct TestItem {
    std::string version;
    std::string updatedAt;
    ReleaseVariant variant;
    bool installable;
  };

  const std::vector<TestItem> items = {
      {"1.5.0", "2027-01-01T00:00:00Z", ReleaseVariant::Full, false},  // too large -> skip
      {"1.4.1-dev+8542", "2026-12-22T10:00:00Z", ReleaseVariant::Full, true},
      {"1.4.1-dev+8542", "2026-12-22T10:00:00Z", ReleaseVariant::Standard, true},
      {"1.4.1-dev+8500", "2026-12-20T10:00:00Z", ReleaseVariant::Standard, true},
  };

  CHECK(ota_release::findNewestInstallableIndex(items) == 2);

  CHECK(ota_release::formatBundleId("latest", ReleaseVariant::Standard) == "latest/standard");
  CHECK(ota_release::formatBundleId("latest", ReleaseVariant::Full) == "latest/full");
  CHECK(ota_release::formatBundleId("v1.5.0", ReleaseVariant::Lean) == "v1.5.0/lean");
  CHECK(ota_release::formatIsoDate("2026-12-22T10:05:00Z") == "2026-12-22");
  CHECK(ota_release::formatIsoDate("bad") == "");
}
