#pragma once

// A stop check for work that blocks the loop, as the idle wait's wake test: a closed button contact, or a
// touch INT line off the level it rested at when the work began. rawInputActive() alone misses a touch:
// the GT911 is read over I2C only by update(). Once seen, a press stays seen until armed again, so work
// that ended early can tell a press from a failure.
class InputWatch {
 public:
  // watchLine false: no INT line to watch (no touch, or a controller whose INT is not a report signal).
  void arm(const bool watchLine, const int restLevel) {
    line = watchLine;
    rest = restLevel;
    pressed = false;
  }
  bool poll(const bool contactClosed, const int level) {
    pressed = pressed || contactClosed || (line && level != rest);
    return pressed;
  }
  bool seen() const { return pressed; }

 private:
  bool line = false;
  int rest = 0;
  bool pressed = false;
};
