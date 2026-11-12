#include "network/server/RequestOriginPolicy.h"

#if defined(SIMULATOR) || defined(CROSSPOINT_HOST_BUILD)
#include <arpa/inet.h>
#else
#include <lwip/sockets.h>
#endif

#include <algorithm>
#include <cctype>
#include <string_view>

#include "util/UrlUtils.h"

namespace network {
namespace {

bool localAuthority(const std::string& authority) {
  if (authority.empty() || authority.find_first_of("/?#@\\ \t\r\n") != std::string::npos) return false;
  const std::string url = "http://" + authority;
  if (!UrlUtils::sameOrigin(url, url)) return false;

  if (authority.front() == '[') {
    const auto end = authority.find(']');
    const auto address = authority.substr(1, end - 1);
    in6_addr binary{};
    return inet_pton(AF_INET6, address.c_str(), &binary) == 1;
  }
  std::string host = authority.substr(0, authority.find(':'));
  std::transform(host.begin(), host.end(), host.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (host == "crosspoint" || host == "localhost") return true;
  if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0) {
    return std::all_of(host.begin(), host.end(),
                       [](unsigned char ch) { return std::isalnum(ch) || ch == '-' || ch == '.'; });
  }
  in_addr binary{};
  return std::count(host.begin(), host.end(), '.') == 3 && inet_pton(AF_INET, host.c_str(), &binary) == 1;
}

}  // namespace

OriginVerdict evaluateRequestOrigin(const std::string& host, const std::string& origin) {
  if (!host.empty() && !localAuthority(host)) return OriginVerdict::ForeignHost;
  if (origin.empty()) return OriginVerdict::Allow;
  constexpr std::string_view prefix = "http://";
  if (origin.compare(0, prefix.size(), prefix) != 0 || !localAuthority(origin.substr(prefix.size()))) {
    return OriginVerdict::CrossSite;
  }
  return UrlUtils::sameOrigin("http://" + host, origin) ? OriginVerdict::Allow : OriginVerdict::CrossSite;
}

}  // namespace network
