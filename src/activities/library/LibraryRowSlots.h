#pragma once

#include <algorithm>
#include <vector>

// Rotates a list window's row slots after the window moved from previousFirst
// to first, so the slot at row r again holds entry first + r. Slots that
// scrolled out come round to the other end, where their entry tags miss.
template <typename Slot>
void alignRowSlots(std::vector<Slot>& slots, const int previousFirst, const int first) {
  const int shift = first - previousFirst;
  const int count = static_cast<int>(slots.size());
  if (shift > 0 && shift < count) {
    std::rotate(slots.begin(), slots.begin() + shift, slots.end());
  } else if (shift < 0 && -shift < count) {
    std::rotate(slots.begin(), slots.end() + shift, slots.end());
  }
}
