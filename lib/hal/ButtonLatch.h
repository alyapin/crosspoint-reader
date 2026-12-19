#pragma once

#include <cstdint>

// Buttons seen closed by work that blocked the loop, so update() could not
// sample them. A press the debounce then commits takes the usual path; one
// whose contact opened before it could is reported as a click, so the tap that
// stopped the work still acts.
class ButtonLatch {
 public:
  // Two samples a debounce interval apart, as the debounce itself requires. A
  // button the debounce already holds as pressed reports its own release.
  void latch(const uint8_t first, const uint8_t second, const uint8_t committed) {
    latched |= first & second & ~committed;
  }

  // After each debounce update: the buttons to report as a click now.
  uint8_t settle(const uint8_t pressed, const bool debouncePending) {
    if (latched == 0 || debouncePending) return 0;
    const uint8_t clicks = latched & ~pressed;
    latched = 0;
    return clicks;
  }

 private:
  uint8_t latched = 0;
};
