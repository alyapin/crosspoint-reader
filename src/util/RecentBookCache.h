#pragma once

#include <cstdint>

#include "util/BookProgress.h"

// What Home last read from the card about a recent book, in memory only: whether
// the file is there and its saved position, valid while the files epoch (bumped
// whenever a book file or cache may have changed) is still checkedEpoch.
struct RecentBookCache {
  uint32_t checkedEpoch = 0;
  bool present = false;
  bool positionKnown = false;
  BookPosition position;

  // Brings the cache up to epoch and says whether the file is on the card.
  // exists() and load() read the card, and only for what is not known.
  template <typename Exists, typename Load>
  bool refresh(const uint32_t epoch, const bool wantPosition, Exists exists, Load load) {
    if (checkedEpoch != epoch) {
      checkedEpoch = epoch;
      present = exists();
      positionKnown = false;
    }
    if (present && wantPosition && !positionKnown) {
      position = load();
      positionKnown = !position.unreadable;
    }
    return present;
  }

  // The position the reader read back with the book open; nullptr when it has none.
  void note(const uint32_t epoch, const BookPosition* known) {
    positionKnown = known != nullptr;
    if (!known) return;
    position = *known;
    checkedEpoch = epoch;
    present = true;
  }

  // The book moved: look it up again.
  void forget() { checkedEpoch = 0; }
};
