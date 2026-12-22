#pragma once

#include <string>

struct OpdsServer;  // defined in OpdsServerStore.h

namespace core {

struct OpdsCredentials {
  std::string username;
  std::string password;
};

// True when an explicit sync URL targets a different origin (scheme, host or
// effective port) than the OPDS server, so stored OPDS secrets must not be copied.
bool syncUrlNeedsExplicitCredentials(const OpdsServer& server, const std::string& syncUrl);

// Saves the OPDS credentials for KOReader sync with binary document matching.
// An explicit sync base overrides the legacy OPDS origin + "/api/koreader" default
// only when it shares the OPDS server's origin; returns "" if asked to copy stored
// secrets across origins or if no origin can be derived.
std::string applyOpdsServerToKoreaderSync(const OpdsServer& server, const std::string& explicitSyncUrl = "");

// Saves caller-supplied credentials for KOReader sync without copying any stored
// OPDS secrets or custom headers (clears KOReader custom headers).
// Returns the persisted base URL or an empty string if no usable host exists.
std::string applyOpdsServerToKoreaderSync(const OpdsServer& server, const std::string& explicitSyncUrl,
                                          const OpdsCredentials& explicitCredentials);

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
