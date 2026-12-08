#pragma once

#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

namespace OpdsPagination {

namespace detail {

inline bool parsePositiveInt(const std::string& s, size_t& out) {
  if (s.empty()) {
    return false;
  }
  size_t value = 0;
  for (const char c : s) {
    if (!std::isdigit(static_cast<unsigned char>(c))) {
      return false;
    }
    const size_t digit = static_cast<size_t>(c - '0');
    if (value > (static_cast<size_t>(-1) - digit) / 10) {
      return false;
    }
    value = value * 10 + digit;
  }
  if (value == 0) {
    return false;
  }
  out = value;
  return true;
}

inline size_t chooseContinuationSize(const size_t currentPage, const size_t currentSize, const size_t parsedEntries) {
  if (currentPage <= 1) {
    return parsedEntries;
  }
  // Prefer the largest divisor of currentSize that fits in parsedEntries so
  // subsequent pages align cleanly on multiples of currentSize.
  for (size_t d = parsedEntries; d >= 2; --d) {
    if (currentSize % d == 0) {
      return d;
    }
  }
  const size_t half = currentSize / 2;
  const size_t fallback = parsedEntries < half ? parsedEntries : half;
  return fallback >= 1 ? fallback : 1;
}

}  // namespace detail

// When a paginated OPDS feed (using `size=` and 1-based `page=`) truncates
// mid-page after `parsedEntries`, following the server's `rel="next"` link
// (page + 1 at the original size) would skip unread entries on the truncated
// page. Re-request with a smaller `size=` starting at or just before the first
// unread entry so every book in the catalog remains reachable.
//
// Falls back to `serverNextUrl` when the URL has no `size=` parameter, when
// `parsedEntries == 0`, or when `parsedEntries >= size`.
inline std::string buildTruncationContinuationUrl(const std::string& feedUrl, const size_t parsedEntries,
                                                  const std::string& serverNextUrl) {
  if (parsedEntries == 0) {
    return serverNextUrl;
  }

  const size_t qPos = feedUrl.find('?');
  if (qPos == std::string::npos) {
    return serverNextUrl;
  }

  const size_t fragPos = feedUrl.find('#', qPos + 1);
  const std::string base = feedUrl.substr(0, qPos);
  const std::string query =
      (fragPos == std::string::npos) ? feedUrl.substr(qPos + 1) : feedUrl.substr(qPos + 1, fragPos - qPos - 1);
  const std::string fragment = (fragPos == std::string::npos) ? std::string() : feedUrl.substr(fragPos);

  std::vector<std::pair<std::string, std::string>> params;
  size_t pos = 0;
  size_t currentPage = 1;
  size_t currentSize = 0;
  bool hasSize = false;
  bool hasPage = false;

  while (pos <= query.size()) {
    const size_t amp = query.find('&', pos);
    const std::string token = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
    if (!token.empty()) {
      const size_t eq = token.find('=');
      const std::string key = (eq == std::string::npos) ? token : token.substr(0, eq);
      const std::string val = (eq == std::string::npos) ? std::string() : token.substr(eq + 1);
      if (key == "size") {
        size_t parsed = 0;
        if (detail::parsePositiveInt(val, parsed)) {
          currentSize = parsed;
          hasSize = true;
        }
      } else if (key == "page") {
        size_t parsed = 0;
        if (detail::parsePositiveInt(val, parsed)) {
          currentPage = parsed;
          hasPage = true;
        }
      }
      params.emplace_back(key, val);
    }
    if (amp == std::string::npos) {
      break;
    }
    pos = amp + 1;
  }

  if (!hasSize || currentSize <= parsedEntries) {
    return serverNextUrl;
  }

  const size_t newSize = detail::chooseContinuationSize(currentPage, currentSize, parsedEntries);
  const size_t nextOffset = (currentPage - 1) * currentSize + parsedEntries;
  const size_t newPage = (nextOffset / newSize) + 1;

  std::string rebuilt = base;
  rebuilt.push_back('?');
  bool first = true;
  auto appendParam = [&](const std::string& k, const std::string& v) {
    if (!first) {
      rebuilt.push_back('&');
    }
    first = false;
    rebuilt += k;
    rebuilt.push_back('=');
    rebuilt += v;
  };

  for (const auto& kv : params) {
    if (kv.first == "page") {
      appendParam("page", std::to_string(newPage));
    } else if (kv.first == "size") {
      appendParam("size", std::to_string(newSize));
    } else if (kv.second.empty() && feedUrl.find(kv.first + "=") == std::string::npos) {
      if (!first) {
        rebuilt.push_back('&');
      }
      first = false;
      rebuilt += kv.first;
    } else {
      appendParam(kv.first, kv.second);
    }
  }
  if (!hasPage) {
    appendParam("page", std::to_string(newPage));
  }
  rebuilt += fragment;
  return rebuilt;
}

}  // namespace OpdsPagination
