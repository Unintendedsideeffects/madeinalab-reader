#pragma once

#include <optional>
#include <string>

#include "OpdsServerStore.h"

namespace core {

constexpr size_t kProvisioningBodyLimit = 2048;
constexpr size_t kProvisioningUrlLimit = 255;

struct SyncProvisioning {
  std::string url;
  std::string username;
  std::string password;
  uint8_t matchMethod = 0;
};

struct StackProvisioning {
  OpdsServer opds;
  std::optional<SyncProvisioning> kosync;
};

bool isProvisioningHttpsUrl(const std::string& url);
std::string trimProvisioningUrl(std::string url);
std::optional<StackProvisioning> parseStackProvisioning(const std::string& json);
bool upsertProvisionedOpds(OpdsServerStore& store, const OpdsServer& server);
void applyProvisionedSync(const SyncProvisioning& sync);

}  // namespace core
