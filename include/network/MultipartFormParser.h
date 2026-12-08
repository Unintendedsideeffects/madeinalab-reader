#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

namespace network::multipart {

inline constexpr size_t kMaxBoundaryLen = 128;
inline constexpr size_t kMaxPartHeaders = 32;

inline char asciiLower(const char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

inline bool equalsIgnoreCase(const char* a, const size_t aLen, const char* b) {
  if (a == nullptr || b == nullptr) {
    return false;
  }
  const size_t bLen = std::strlen(b);
  if (aLen != bLen) {
    return false;
  }
  for (size_t i = 0; i < aLen; ++i) {
    if (asciiLower(a[i]) != asciiLower(b[i])) {
      return false;
    }
  }
  return true;
}

inline bool startsWithIgnoreCase(const char* str, const size_t len, const char* prefix) {
  if (str == nullptr || prefix == nullptr) {
    return false;
  }
  const size_t prefixLen = std::strlen(prefix);
  if (len < prefixLen) {
    return false;
  }
  return equalsIgnoreCase(str, prefixLen, prefix);
}

inline void trimHorizontalWhitespace(const char* data, const size_t len, size_t& outStart, size_t& outLen) {
  size_t start = 0;
  while (start < len && (data[start] == ' ' || data[start] == '\t')) {
    ++start;
  }
  size_t end = len;
  while (end > start && (data[end - 1] == ' ' || data[end - 1] == '\t')) {
    --end;
  }
  outStart = start;
  outLen = end - start;
}

inline bool parseStrictUint64(const char* data, const size_t len, uint64_t& outValue) {
  if (data == nullptr || len == 0) {
    return false;
  }
  uint64_t value = 0;
  for (size_t i = 0; i < len; ++i) {
    const unsigned char c = static_cast<unsigned char>(data[i]);
    if (c < '0' || c > '9') {
      return false;
    }
    const uint64_t digit = static_cast<uint64_t>(c - '0');
    if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10) {
      return false;
    }
    value = value * 10 + digit;
  }
  outValue = value;
  return true;
}

// Extracts the boundary token from a Content-Type header value such as:
//   multipart/form-data; boundary=----WebKitFormBoundaryXXXX
//   multipart/form-data; charset=utf-8; boundary="abc123"; extra=1
inline bool extractBoundary(const char* contentType, const size_t len, char* outBoundary, const size_t outSize,
                            size_t& outLen) {
  outLen = 0;
  if (contentType == nullptr || outBoundary == nullptr || outSize == 0) {
    return false;
  }
  outBoundary[0] = '\0';

  size_t trimmedStart = 0;
  size_t trimmedLen = 0;
  trimHorizontalWhitespace(contentType, len, trimmedStart, trimmedLen);
  if (!startsWithIgnoreCase(contentType + trimmedStart, trimmedLen, "multipart/")) {
    return false;
  }

  size_t pos = trimmedStart;
  const size_t end = trimmedStart + trimmedLen;
  while (pos < end) {
    // Advance to the next semicolon parameter separator.
    while (pos < end && contentType[pos] != ';') {
      ++pos;
    }
    if (pos >= end) {
      break;
    }
    ++pos;  // skip ';'

    while (pos < end && (contentType[pos] == ' ' || contentType[pos] == '\t')) {
      ++pos;
    }

    const size_t paramStart = pos;
    while (pos < end && contentType[pos] != '=' && contentType[pos] != ';') {
      ++pos;
    }
    if (pos >= end || contentType[pos] != '=') {
      continue;
    }

    size_t nameOff = 0;
    size_t nameLen = 0;
    trimHorizontalWhitespace(contentType + paramStart, pos - paramStart, nameOff, nameLen);
    ++pos;  // skip '='

    while (pos < end && (contentType[pos] == ' ' || contentType[pos] == '\t')) {
      ++pos;
    }

    size_t valStart = pos;
    size_t valLen = 0;
    if (pos < end && contentType[pos] == '"') {
      ++pos;
      valStart = pos;
      while (pos < end && contentType[pos] != '"') {
        ++pos;
      }
      if (pos >= end) {
        return false;  // Unterminated quoted boundary.
      }
      valLen = pos - valStart;
      ++pos;  // skip closing quote
    } else {
      while (pos < end && contentType[pos] != ';') {
        ++pos;
      }
      size_t rawOff = 0;
      trimHorizontalWhitespace(contentType + valStart, pos - valStart, rawOff, valLen);
      valStart += rawOff;
    }

    if (!equalsIgnoreCase(contentType + paramStart + nameOff, nameLen, "boundary")) {
      continue;
    }

    if (valLen == 0 || valLen > kMaxBoundaryLen || valLen >= outSize) {
      return false;
    }
    for (size_t i = 0; i < valLen; ++i) {
      const char ch = contentType[valStart + i];
      if (ch == '\r' || ch == '\n') {
        return false;
      }
    }

    std::memcpy(outBoundary, contentType + valStart, valLen);
    outBoundary[valLen] = '\0';
    outLen = valLen;
    return true;
  }

  return false;
}

struct PartHeaders {
  bool hasDisposition = false;
  bool isFile = false;
  std::string name;
  std::string filename;
  std::string contentType = "text/plain";
  bool hasContentLength = false;
  uint64_t contentLength = 0;
};

enum class HeaderParseStatus { Ok, EndOfStream, Invalid };

inline bool parseContentDisposition(const char* value, const size_t len, PartHeaders& out) {
  if (value == nullptr || len == 0) {
    return false;
  }

  bool foundName = false;
  size_t pos = 0;

  // Skip disposition type (e.g. "form-data") up to the first semicolon.
  while (pos < len && value[pos] != ';') {
    ++pos;
  }

  while (pos < len) {
    if (value[pos] == ';') {
      ++pos;
    }
    while (pos < len && (value[pos] == ' ' || value[pos] == '\t')) {
      ++pos;
    }
    if (pos >= len) {
      break;
    }

    const size_t paramStart = pos;
    while (pos < len && value[pos] != '=' && value[pos] != ';') {
      ++pos;
    }
    if (pos >= len || value[pos] != '=') {
      continue;
    }

    size_t nameOff = 0;
    size_t nameLen = 0;
    trimHorizontalWhitespace(value + paramStart, pos - paramStart, nameOff, nameLen);
    const char* paramName = value + paramStart + nameOff;
    ++pos;  // skip '='

    while (pos < len && (value[pos] == ' ' || value[pos] == '\t')) {
      ++pos;
    }

    std::string paramValue;
    if (pos < len && value[pos] == '"') {
      ++pos;
      while (pos < len && value[pos] != '"') {
        if (value[pos] == '\\' && pos + 1 < len) {
          ++pos;
        }
        paramValue.push_back(value[pos]);
        ++pos;
      }
      if (pos < len && value[pos] == '"') {
        ++pos;
      }
      while (pos < len && value[pos] != ';') {
        ++pos;
      }
    } else {
      const size_t valStart = pos;
      while (pos < len && value[pos] != ';') {
        ++pos;
      }
      size_t valOff = 0;
      size_t valLen = 0;
      trimHorizontalWhitespace(value + valStart, pos - valStart, valOff, valLen);
      paramValue.assign(value + valStart + valOff, valLen);
    }

    if (equalsIgnoreCase(paramName, nameLen, "name")) {
      out.name = paramValue;
      foundName = true;
    } else if (equalsIgnoreCase(paramName, nameLen, "filename")) {
      out.filename = paramValue;
      out.isFile = true;
    }
  }

  return foundName;
}

// Reads all multipart part headers until the blank line separator ("\r\n").
// Handles arbitrary header order and skips extension headers (such as OkHttp's
// part-level Content-Length or Content-Transfer-Encoding) instead of leaving the
// blank separator line unread in the body stream.
template <typename ReadLineFn>
HeaderParseStatus parsePartHeaders(ReadLineFn&& readLine, PartHeaders& out) {
  out = PartHeaders{};
  std::string line;

  for (size_t count = 0; count <= kMaxPartHeaders; ++count) {
    if (!readLine(line)) {
      return HeaderParseStatus::EndOfStream;
    }
    if (line.empty()) {
      return out.hasDisposition ? HeaderParseStatus::Ok : HeaderParseStatus::Invalid;
    }
    if (count == kMaxPartHeaders) {
      return HeaderParseStatus::Invalid;
    }

    const size_t colon = line.find(':');
    if (colon == std::string::npos) {
      return HeaderParseStatus::Invalid;
    }

    size_t keyOff = 0;
    size_t keyLen = 0;
    trimHorizontalWhitespace(line.c_str(), colon, keyOff, keyLen);

    size_t valOff = 0;
    size_t valLen = 0;
    trimHorizontalWhitespace(line.c_str() + colon + 1, line.size() - colon - 1, valOff, valLen);
    const char* valPtr = line.c_str() + colon + 1 + valOff;

    if (equalsIgnoreCase(line.c_str() + keyOff, keyLen, "Content-Disposition")) {
      if (!parseContentDisposition(valPtr, valLen, out)) {
        return HeaderParseStatus::Invalid;
      }
      out.hasDisposition = true;
    } else if (equalsIgnoreCase(line.c_str() + keyOff, keyLen, "Content-Type")) {
      if (valLen > 0) {
        out.contentType.assign(valPtr, valLen);
      }
    } else if (equalsIgnoreCase(line.c_str() + keyOff, keyLen, "Content-Length")) {
      uint64_t parsedLength = 0;
      if (!parseStrictUint64(valPtr, valLen, parsedLength)) {
        return HeaderParseStatus::Invalid;
      }
      out.hasContentLength = true;
      out.contentLength = parsedLength;
    }
  }

  return HeaderParseStatus::Invalid;
}

enum class BodyStreamStatus { MoreParts, Done, Aborted, SizeMismatch };

// Streams a binary file part body until "\r\n--<boundary>", preserving every
// payload byte verbatim (including leading 0xE9, embedded CRLFs, and partial
// boundary prefixes). Verifies exact byte count when the part declared a
// Content-Length header.
template <typename ReadByteFn, typename WriteByteFn, typename ReadLineFn>
BodyStreamStatus streamFilePartBody(ReadByteFn&& readByte, WriteByteFn&& writeByte, ReadLineFn&& readLine,
                                    const char* boundary, const size_t boundaryLen, const bool hasDeclaredLength,
                                    const uint64_t declaredLength, uint64_t& outBytesWritten) {
  outBytesWritten = 0;
  if (boundary == nullptr || boundaryLen == 0 || boundaryLen > kMaxBoundaryLen) {
    return BodyStreamStatus::Aborted;
  }
  for (size_t i = 0; i < boundaryLen; ++i) {
    if (boundary[i] == '\r' || boundary[i] == '\n') {
      return BodyStreamStatus::Aborted;
    }
  }

  char fastBoundary[kMaxBoundaryLen + 5];
  fastBoundary[0] = '\r';
  fastBoundary[1] = '\n';
  fastBoundary[2] = '-';
  fastBoundary[3] = '-';
  std::memcpy(fastBoundary + 4, boundary, boundaryLen);
  const size_t fastBoundaryLen = 4 + boundaryLen;
  fastBoundary[fastBoundaryLen] = '\0';

  auto emitByte = [&](const uint8_t byte) -> bool {
    if (hasDeclaredLength && outBytesWritten >= declaredLength) {
      return false;
    }
    writeByte(byte);
    ++outBytesWritten;
    return true;
  };

  size_t boundaryPtr = 0;
  while (true) {
    const int ret = readByte();
    if (ret < 0) {
      return BodyStreamStatus::Aborted;
    }
    const uint8_t in = static_cast<uint8_t>(ret);
    if (in == static_cast<uint8_t>(fastBoundary[boundaryPtr])) {
      ++boundaryPtr;
      if (boundaryPtr == fastBoundaryLen) {
        break;
      }
    } else {
      for (size_t i = 0; i < boundaryPtr; ++i) {
        if (!emitByte(static_cast<uint8_t>(fastBoundary[i]))) {
          return BodyStreamStatus::SizeMismatch;
        }
      }
      // Because '\r' cannot appear inside the boundary token, the longest proper
      // prefix of fastBoundary that can match the current suffix is at most 1.
      if (in == static_cast<uint8_t>(fastBoundary[0])) {
        boundaryPtr = 1;
      } else {
        if (!emitByte(in)) {
          return BodyStreamStatus::SizeMismatch;
        }
        boundaryPtr = 0;
      }
    }
  }

  if (hasDeclaredLength && outBytesWritten != declaredLength) {
    return BodyStreamStatus::SizeMismatch;
  }

  std::string trailer;
  const bool gotTrailerLine = readLine(trailer);
  size_t tOff = 0;
  size_t tLen = 0;
  trimHorizontalWhitespace(trailer.c_str(), trailer.size(), tOff, tLen);
  if (tLen == 2 && trailer[tOff] == '-' && trailer[tOff + 1] == '-') {
    return BodyStreamStatus::Done;
  }
  if (!gotTrailerLine) {
    return BodyStreamStatus::Aborted;
  }
  if (tLen == 0) {
    return BodyStreamStatus::MoreParts;
  }
  return BodyStreamStatus::Aborted;
}

}  // namespace network::multipart
