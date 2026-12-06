#pragma once

class HalClock {
 public:
  bool isAvailable() const { return false; }
};

inline HalClock halClock;
