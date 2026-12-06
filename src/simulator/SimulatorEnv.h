#pragma once

#ifdef SIMULATOR
#include <cstdlib>
#include <string>

namespace simulatorEnv {

inline const char* get(const char* suffix) {
  if (const char* value = std::getenv((std::string("MADEINALAB_") + suffix).c_str())) return value;
  return std::getenv((std::string("FORKDRIFT_") + suffix).c_str());
}

}  // namespace simulatorEnv
#endif
