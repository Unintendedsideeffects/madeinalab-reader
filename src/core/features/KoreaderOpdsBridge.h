#pragma once

#include <string>

struct OpdsServer;  // defined in OpdsServerStore.h

namespace core {

struct OpdsCredentials {
  std::string username;
  std::string password;
};

// Saves the OPDS credentials for KOReader sync with binary document matching.
// An explicit sync base overrides the legacy OPDS origin + "/api/koreader" default.
// Returns the persisted base URL or an empty string if no origin can be derived.
std::string applyOpdsServerToKoreaderSync(const OpdsServer& server, const std::string& explicitSyncUrl = "");

#if CROSSPOINT_HOST_BUILD
namespace test_hooks {
extern std::string (*getKoreaderUsername)();
extern std::string (*getKoreaderPassword)();
extern std::string (*getKoreaderServerUrl)();
extern void (*setKoreaderCustomHeader)(size_t slot, const std::string& name, const std::string& value);
}  // namespace test_hooks
#endif

// Returns the credentials to use for an OPDS fetch: the server's own if set,
// otherwise the KOReader-sync credentials when they target the same host.
// (The stores are otherwise disjoint; the settings UI implies they carry over.)
OpdsCredentials effectiveOpdsCredentials(const OpdsServer& server);

}  // namespace core
