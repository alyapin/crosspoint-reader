#pragma once

#include <cstddef>
#include <cstdint>

// When Home may rebuild a stale library index on its own, so the Library opens
// without the blocking rebuild after an upload. Decision logic only, so host
// tests can drive it; main.cpp gathers the state and runs the build.
//
// One attempt per idle stretch (a stretch ends with the next input), so the
// dirty-marker check costs one SD lookup per stretch, and a walk the user cut
// short waits for the next one. A build that failed on its own is not retried
// until reboot: the Library's blocking rebuild stays the fallback. A deferred
// one waits for the next stretch.
class IdleIndexBuild {
 public:
  static constexpr uint32_t IDLE_MS = 2000;
  // The reader's floor for its background chapter builds.
  static constexpr size_t MIN_FREE_HEAP = 32 * 1024;
  static constexpr size_t MIN_MAX_ALLOC = 16 * 1024;
  enum class Outcome { Built, NotNeeded, Interrupted, Deferred, Failed };

  static bool heapAllows(const size_t freeHeap, const size_t maxBlock) {
    return freeHeap >= MIN_FREE_HEAP && maxBlock >= MIN_MAX_ALLOC;
  }

  bool due(const uint32_t nowMs, const uint32_t lastActivityMs, const bool homeIdle) const {
    return homeIdle && !gaveUp && !(tried && triedFor == lastActivityMs) && nowMs - lastActivityMs >= IDLE_MS;
  }

  void record(const uint32_t lastActivityMs, const Outcome outcome) {
    tried = true;
    triedFor = lastActivityMs;
    if (outcome == Outcome::Failed) gaveUp = true;
  }

 private:
  uint32_t triedFor = 0;
  bool tried = false;
  bool gaveUp = false;
};
