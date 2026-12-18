#pragma once

#include <cstdint>

// When Home may rebuild a stale library index on its own, so the Library opens
// without the blocking rebuild after an upload. Decision logic only, so host
// tests can drive it; main.cpp gathers the state and runs the build.
//
// One attempt per idle stretch (a stretch ends with the next input), so the
// dirty-marker check costs one SD lookup per stretch, and a walk the user cut
// short waits for the next one. A build that failed on its own is not retried
// until reboot: the Library's blocking rebuild stays the fallback.
class IdleIndexBuild {
 public:
  static constexpr uint32_t IDLE_MS = 2000;
  enum class Outcome { Built, NotNeeded, Interrupted, Failed };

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
