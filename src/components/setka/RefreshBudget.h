#pragma once

#include <atomic>
#include <cstdint>

namespace setka {

// The refresh budget the OS screens share (Home, its tabs and menus, shelves).
// A screen change paints FAST; a HALF clears the ghosting after screensPerHalf
// screen changes, after updatesPerHalf in-screen updates, and on the first
// change after a screen that leaves heavy residue. Any HALF restarts both counts.
// Starts with residue: the boot splash or the frame left before a restart.
class RefreshBudget {
 public:
  constexpr RefreshBudget(const int screensPerHalf, const int updatesPerHalf)
      : screensPerHalf_(screensPerHalf), updatesPerHalf_(updatesPerHalf) {}

  // Each returns true when this paint must be a HALF.
  bool screenChange() {
    if (residue_.load(std::memory_order_relaxed) || ++screens_ >= screensPerHalf_) return half();
    return false;
  }
  bool update() {
    if (updates_ >= updatesPerHalf_) return half();
    ++updates_;
    return false;
  }
  bool half() {
    screens_ = 0;
    updates_ = 0;
    residue_.store(false, std::memory_order_relaxed);
    return true;
  }
  void noteResidue() { residue_.store(true, std::memory_order_relaxed); }
  void clearResidue() { residue_.store(false, std::memory_order_relaxed); }
  void setLimits(const int screensPerHalf, const int updatesPerHalf) {
    screensPerHalf_ = screensPerHalf;
    updatesPerHalf_ = updatesPerHalf;
  }

 private:
  int screensPerHalf_;
  int updatesPerHalf_;
  int screens_ = 0;
  int updates_ = 0;
  std::atomic<bool> residue_{true};
};

// The screen on the panel leaves heavy residue (an image, a game board, the
// sleep screen): the next OS screen paints HALF.
void noteHeavyResidue();
// A reader page is on the panel: heavy residue, except on UC8179, where the next
// OS screen paints FAST.
void noteReaderPage();
// UC8179: a book opened from the OS screens may paint its first page FAST.
bool fastBookOpen();

}  // namespace setka
