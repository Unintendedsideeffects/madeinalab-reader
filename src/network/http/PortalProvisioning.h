#pragma once

#include <string>

#include "core/features/StackProvisioning.h"

namespace portal {

struct Check {
  bool ok = false;
  int status = 0;
  const char* error = nullptr;
};

struct Verification {
  Check opds;
  int entries = 0;
  Check kosync;
};

struct Reply {
  int status = 0;
  std::string body;
  const char* error = nullptr;
  uint32_t retryAfter = 0;
};

Reply post(const std::string& url, const std::string& field = "", const std::string& value = "");
Check testSync();
Verification applyAndVerify(const core::StackProvisioning& config);
bool isBaseUrl(const std::string& url);
std::string loadBaseUrl();
bool saveBaseUrl(const std::string& url);

}  // namespace portal
