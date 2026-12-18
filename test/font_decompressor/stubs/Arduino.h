#pragma once

#include <cstddef>
#include <cstdint>

inline uint32_t millis() { return 0; }
inline uint32_t micros() { return 0; }

struct FakeEsp {
  size_t freeHeap = 200 * 1024;
  size_t getFreeHeap() const { return freeHeap; }
};
inline FakeEsp ESP;
