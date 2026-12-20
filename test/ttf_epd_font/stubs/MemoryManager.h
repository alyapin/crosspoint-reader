#pragma once
// Host stub: no caches to evict on the host.
#include <cstddef>

namespace freeink {

class MemoryManager {
 public:
  static MemoryManager& instance() {
    static MemoryManager inst;
    return inst;
  }
  bool ensureFree(size_t) { return true; }
};

}  // namespace freeink
