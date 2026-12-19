#pragma once

#include <cstdint>

inline unsigned long millis() { return 0; }

struct FakeEsp {
  uint32_t getMaxAllocHeap() const { return 1024 * 1024; }
};

inline FakeEsp ESP;
