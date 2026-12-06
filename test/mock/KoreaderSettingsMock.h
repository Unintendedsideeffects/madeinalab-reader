#pragma once

#include <cstdint>
#include <string>

struct KoreaderSettingsMock {
  std::string url;
  std::string username;
  std::string password;
  uint8_t matchMethod = 0;
  unsigned saves = 0;
};

extern KoreaderSettingsMock koreaderSettingsMock;
