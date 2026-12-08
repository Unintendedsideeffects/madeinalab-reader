#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "network/MultipartFormParser.h"
#include "util/InputValidation.h"

namespace {

struct ByteCursor {
  const std::vector<uint8_t>& data;
  size_t pos = 0;

  int readByte() {
    if (pos >= data.size()) {
      return -1;
    }
    return static_cast<int>(data[pos++]);
  }

  // Matches readMultipartLine() in scripts/patch_webserver_parsing.py.
  bool readLine(std::string& out) {
    out.clear();
    while (out.size() <= 1024) {
      const int c = readByte();
      if (c < 0) {
        return false;
      }
      if (c == '\r') {
        const int next = readByte();
        return next == '\n';
      }
      if (c == '\n') {
        return true;
      }
      out.push_back(static_cast<char>(c));
    }
    return false;
  }
};

void appendString(std::vector<uint8_t>& buf, const std::string& s) { buf.insert(buf.end(), s.begin(), s.end()); }

void appendBytes(std::vector<uint8_t>& buf, const std::vector<uint8_t>& bytes) {
  buf.insert(buf.end(), bytes.begin(), bytes.end());
}

struct ParsedMultipartResult {
  bool ok = false;
  network::multipart::HeaderParseStatus headerStatus = network::multipart::HeaderParseStatus::Invalid;
  network::multipart::BodyStreamStatus bodyStatus = network::multipart::BodyStreamStatus::Aborted;
  network::multipart::PartHeaders headers;
  std::vector<uint8_t> fileBytes;
  uint64_t bytesWritten = 0;
};

ParsedMultipartResult parseSingleFileMultipart(const std::string& contentTypeHeader,
                                               const std::vector<uint8_t>& wireBody) {
  ParsedMultipartResult res;
  char boundary[network::multipart::kMaxBoundaryLen + 1];
  size_t boundaryLen = 0;
  if (!network::multipart::extractBoundary(contentTypeHeader.c_str(), contentTypeHeader.size(), boundary,
                                           sizeof(boundary), boundaryLen)) {
    return res;
  }

  ByteCursor cursor{wireBody, 0};
  std::string firstLine;
  if (!cursor.readLine(firstLine)) {
    return res;
  }
  const std::string expectedFirst = std::string("--") + boundary;
  if (firstLine != expectedFirst) {
    return res;
  }

  res.headerStatus =
      network::multipart::parsePartHeaders([&](std::string& line) { return cursor.readLine(line); }, res.headers);
  if (res.headerStatus != network::multipart::HeaderParseStatus::Ok) {
    return res;
  }

  res.bodyStatus = network::multipart::streamFilePartBody(
      [&]() { return cursor.readByte(); }, [&](const uint8_t b) { res.fileBytes.push_back(b); },
      [&](std::string& trailer) { return cursor.readLine(trailer); }, boundary, boundaryLen,
      res.headers.hasContentLength, res.headers.contentLength, res.bytesWritten);
  res.ok = (res.bodyStatus == network::multipart::BodyStreamStatus::Done ||
            res.bodyStatus == network::multipart::BodyStreamStatus::MoreParts);
  return res;
}

std::vector<uint8_t> makeFirmwareLikePayload(const std::string& boundary) {
  std::vector<uint8_t> payload;
  // Real ESP32 image magic header: 0xE9 0x06 0x02 0x4F ...
  payload.push_back(0xE9);
  payload.push_back(0x06);
  payload.push_back(0x02);
  payload.push_back(0x4F);

  // Every possible byte value 0x00..0xFF.
  for (int i = 0; i < 256; ++i) {
    payload.push_back(static_cast<uint8_t>(i));
  }

  // Embedded CR, LF, CRLF, CRLF-, CRLF--, partial boundary prefixes, and double-CR before boundary.
  appendString(payload, "\r");
  appendString(payload, "\n");
  appendString(payload, "\r\n");
  appendString(payload, "\r\n-");
  appendString(payload, "\r\n--");
  appendString(payload, "\r\n--" + boundary.substr(0, boundary.size() / 2));
  appendString(payload, "\r\r\n--" + boundary.substr(0, 6));
  appendString(payload, "\r\n--\r\n--" + boundary.substr(0, 4));
  appendString(payload, "\r\n-");  // ends immediately with partial boundary prefix before real delimiter
  return payload;
}

}  // namespace

TEST_CASE("MultipartFormParser: OkHttp request with part Content-Length preserves 0xE9 magic") {
  // Exact wire shape emitted by OkHttp MultipartBody (Retrofit @Multipart @POST("/upload")).
  // Stock Arduino-ESP32 Parsing.cpp consumed Content-Length as the blank separator and
  // wrote the real "\r\n" (0x0D 0x0A) as bytes 0..1 of the stored file.
  const std::string boundary = "3c8e7f12-9a4b-4d0e-b8c1-5a2d6f8901ab";
  const std::vector<uint8_t> expected = makeFirmwareLikePayload(boundary);

  std::vector<uint8_t> wire;
  appendString(wire, "--" + boundary + "\r\n");
  appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"madeinalab-firmware-a2c8c22.bin\"\r\n");
  appendString(wire, "Content-Type: application/octet-stream\r\n");
  appendString(wire, "Content-Length: " + std::to_string(expected.size()) + "\r\n");
  appendString(wire, "\r\n");
  appendBytes(wire, expected);
  appendString(wire, "\r\n--" + boundary + "--\r\n");

  const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
  REQUIRE(result.ok);
  CHECK(result.bodyStatus == network::multipart::BodyStreamStatus::Done);
  CHECK(result.headers.isFile);
  CHECK(result.headers.name == "file");
  CHECK(result.headers.filename == "madeinalab-firmware-a2c8c22.bin");
  CHECK(result.headers.contentType == "application/octet-stream");
  CHECK(result.headers.hasContentLength);
  CHECK(result.headers.contentLength == expected.size());
  CHECK(result.bytesWritten == expected.size());
  REQUIRE(result.fileBytes.size() == expected.size());
  CHECK(result.fileBytes[0] == 0xE9);
  CHECK(result.fileBytes == expected);
}

TEST_CASE("MultipartFormParser: Chrome FormData request round-trips binary payload byte-for-byte") {
  const std::string boundary = "----WebKitFormBoundary7MA4YWxkTrZu0gW";
  const std::vector<uint8_t> expected = makeFirmwareLikePayload(boundary);

  std::vector<uint8_t> wire;
  appendString(wire, "--" + boundary + "\r\n");
  appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"firmware.bin\"\r\n");
  appendString(wire, "Content-Type: application/octet-stream\r\n");
  appendString(wire, "\r\n");
  appendBytes(wire, expected);
  appendString(wire, "\r\n--" + boundary + "--\r\n");

  const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
  REQUIRE(result.ok);
  CHECK(result.bodyStatus == network::multipart::BodyStreamStatus::Done);
  CHECK(result.headers.isFile);
  CHECK(result.headers.filename == "firmware.bin");
  CHECK(!result.headers.hasContentLength);
  REQUIRE(result.fileBytes.size() == expected.size());
  CHECK(result.fileBytes[0] == 0xE9);
  CHECK(result.fileBytes == expected);
}

TEST_CASE("MultipartFormParser: extra, missing, and reordered part headers") {
  const std::string boundary = "----WebKitFormBoundaryReorderTest99";
  const std::vector<uint8_t> expected = {0xE9, 0x06, 0x02, 0x4F, 0x0D, 0x0A, 0x2D, 0x2D, 0x00, 0xFF};

  SUBCASE("4 headers including Content-Transfer-Encoding and Content-Length") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire,
                 "Content-Disposition: form-data; name=\"file\"; filename=\"fw.bin\"; filename*=UTF-8''fw.bin\r\n");
    appendString(wire, "Content-Type: application/octet-stream\r\n");
    appendString(wire, "Content-Transfer-Encoding: binary\r\n");
    appendString(wire, "Content-Length: " + std::to_string(expected.size()) + "\r\n");
    appendString(wire, "\r\n");
    appendBytes(wire, expected);
    appendString(wire, "\r\n--" + boundary + "--\r\n");

    const auto result =
        parseSingleFileMultipart("multipart/form-data; charset=utf-8; boundary=\"" + boundary + "\"", wire);
    REQUIRE(result.ok);
    CHECK(result.headers.filename == "fw.bin");
    CHECK(result.fileBytes == expected);
  }

  SUBCASE("Content-Type before Content-Disposition") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Type: application/octet-stream\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"fw.bin\"\r\n");
    appendString(wire, "\r\n");
    appendBytes(wire, expected);
    appendString(wire, "\r\n--" + boundary + "--\r\n");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    REQUIRE(result.ok);
    CHECK(result.headers.contentType == "application/octet-stream");
    CHECK(result.fileBytes == expected);
  }

  SUBCASE("Content-Disposition + Content-Length with no Content-Type") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"fw.bin\"\r\n");
    appendString(wire, "Content-Length: " + std::to_string(expected.size()) + "\r\n");
    appendString(wire, "\r\n");
    appendBytes(wire, expected);
    appendString(wire, "\r\n--" + boundary + "--\r\n");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    REQUIRE(result.ok);
    CHECK(result.headers.contentType == "text/plain");
    CHECK(result.fileBytes == expected);
  }

  SUBCASE("Zero-byte file and closing boundary without trailing CRLF") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"empty.bin\"\r\n");
    appendString(wire, "Content-Type: application/octet-stream\r\n");
    appendString(wire, "Content-Length: 0\r\n");
    appendString(wire, "\r\n");
    appendString(wire, "\r\n--" + boundary + "--");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    REQUIRE(result.ok);
    CHECK(result.bodyStatus == network::multipart::BodyStreamStatus::Done);
    CHECK(result.fileBytes.empty());
  }
}

TEST_CASE("MultipartFormParser: rejects Content-Length mismatch and truncated streams") {
  const std::string boundary = "----WebKitFormBoundaryErrCheck";
  const std::vector<uint8_t> payload = {0xE9, 0x06, 0x02, 0x4F, 0xAA, 0xBB};

  SUBCASE("Declared Content-Length larger than actual body") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"short.bin\"\r\n");
    appendString(wire, "Content-Length: 10\r\n");
    appendString(wire, "\r\n");
    appendBytes(wire, payload);
    appendString(wire, "\r\n--" + boundary + "--\r\n");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    CHECK(!result.ok);
    CHECK(result.bodyStatus == network::multipart::BodyStreamStatus::SizeMismatch);
  }

  SUBCASE("Declared Content-Length smaller than actual body") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"long.bin\"\r\n");
    appendString(wire, "Content-Length: 4\r\n");
    appendString(wire, "\r\n");
    appendBytes(wire, payload);
    appendString(wire, "\r\n--" + boundary + "--\r\n");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    CHECK(!result.ok);
    CHECK(result.bodyStatus == network::multipart::BodyStreamStatus::SizeMismatch);
  }

  SUBCASE("Truncated body hits EOF before boundary") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"cut.bin\"\r\n");
    appendString(wire, "\r\n");
    appendBytes(wire, payload);

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    CHECK(!result.ok);
    CHECK(result.bodyStatus == network::multipart::BodyStreamStatus::Aborted);
  }

  SUBCASE("Truncated headers hit EOF before blank line") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"cut.bin\"\r\n");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    CHECK(!result.ok);
    CHECK(result.headerStatus == network::multipart::HeaderParseStatus::EndOfStream);
  }

  SUBCASE("Malformed non-numeric part Content-Length is rejected") {
    std::vector<uint8_t> wire;
    appendString(wire, "--" + boundary + "\r\n");
    appendString(wire, "Content-Disposition: form-data; name=\"file\"; filename=\"bad.bin\"\r\n");
    appendString(wire, "Content-Length: 123abc\r\n");
    appendString(wire, "\r\n");

    const auto result = parseSingleFileMultipart("multipart/form-data; boundary=" + boundary, wire);
    CHECK(!result.ok);
    CHECK(result.headerStatus == network::multipart::HeaderParseStatus::Invalid);
  }
}

TEST_CASE("MultipartFormParser: extractBoundary handles quotes, params, and rejects malformed values") {
  char out[network::multipart::kMaxBoundaryLen + 1];
  size_t len = 0;

  const std::string quoted = "multipart/form-data; charset=utf-8; boundary=\"----WebKitFormBoundaryAbC\"; foo=bar";
  REQUIRE(network::multipart::extractBoundary(quoted.c_str(), quoted.size(), out, sizeof(out), len));
  CHECK(std::string(out, len) == "----WebKitFormBoundaryAbC");

  const std::string unquoted = "MULTIPART/FORM-DATA; BOUNDARY=abc-123_XYZ ; extra=1";
  REQUIRE(network::multipart::extractBoundary(unquoted.c_str(), unquoted.size(), out, sizeof(out), len));
  CHECK(std::string(out, len) == "abc-123_XYZ");

  const std::string empty = "multipart/form-data; boundary=";
  CHECK(!network::multipart::extractBoundary(empty.c_str(), empty.size(), out, sizeof(out), len));

  const std::string notMultipart = "application/octet-stream; boundary=abc";
  CHECK(!network::multipart::extractBoundary(notMultipart.c_str(), notMultipart.size(), out, sizeof(out), len));

  const std::string injected = "multipart/form-data; boundary=\"abc\r\ndef\"";
  CHECK(!network::multipart::extractBoundary(injected.c_str(), injected.size(), out, sizeof(out), len));
}

TEST_CASE("InputValidation::parseStrictNonNegativeSize accepts zero and rejects invalid tokens") {
  size_t parsed = 99;
  CHECK((InputValidation::parseStrictNonNegativeSize("0", 1, 100, parsed) && parsed == 0));
  CHECK((InputValidation::parseStrictNonNegativeSize("6209664", 7, 512UL * 1024UL * 1024UL, parsed) &&
         parsed == 6209664));
  CHECK(!InputValidation::parseStrictNonNegativeSize("", 0, 100, parsed));
  CHECK(!InputValidation::parseStrictNonNegativeSize("-1", 2, 100, parsed));
  CHECK(!InputValidation::parseStrictNonNegativeSize("101", 3, 100, parsed));
  CHECK(!InputValidation::parseStrictNonNegativeSize("12x", 3, 100, parsed));
}
