#pragma once

#include <cstddef>

struct HalMemory {
  struct HeapStats {
    size_t freeBytes;
    size_t largestBlockBytes;
  };
  static HeapStats getDefaultHeap() { return {1024 * 1024, 1024 * 1024}; }
};
