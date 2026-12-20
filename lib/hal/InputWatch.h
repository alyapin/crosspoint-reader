#pragma once

#include <cstdint>

// A stop check for work that blocks the loop, as the idle wait's wake test: a closed button contact, or a
// touch INT line off the level it rested at when the work began. rawInputActive() alone misses a touch:
// the GT911 is read over I2C only by update(). Once seen, a press stays seen until armed again, so work
// that ended early can tell a press from a failure.
// The INT line pulses per report, so a poll can fall between pulses. A GT911 also holds each report unread
// until update() takes it, so the controller is asked too, at most every REPORT_POLL_MS: each ask is an I2C read.
class InputWatch {
 public:
  static constexpr uint32_t REPORT_POLL_MS = 5;

  // watchLine false: no INT line to watch (no touch, or a controller whose INT is not a report signal).
  // watchReports false: no controller that holds its reports.
  void arm(const bool watchLine, const int restLevel, const bool watchReports = false) {
    line = watchLine;
    rest = restLevel;
    reports = watchReports;
    asked = false;
    pressed = false;
  }
  bool poll(const bool contactClosed, const int level) {
    pressed = pressed || contactClosed || (line && level != rest);
    return pressed;
  }
  // reportPending() asks the controller; it runs only while the other signals are quiet.
  template <typename ReportPending>
  bool poll(const bool contactClosed, const int level, const uint32_t nowMs, ReportPending&& reportPending) {
    if (poll(contactClosed, level) || !reports || (asked && nowMs - askedAt < REPORT_POLL_MS)) return pressed;
    asked = true;
    askedAt = nowMs;
    pressed = reportPending();
    return pressed;
  }
  bool seen() const { return pressed; }

 private:
  bool line = false;
  int rest = 0;
  bool reports = false;
  bool asked = false;
  uint32_t askedAt = 0;
  bool pressed = false;
};
