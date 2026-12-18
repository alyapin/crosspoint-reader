#include <gtest/gtest.h>

#include <vector>

#include "LibraryRowSlots.h"

namespace {

struct Slot {
  int entry = -1;
};

std::vector<Slot> window(const int first, const int count) {
  std::vector<Slot> slots(static_cast<size_t>(count));
  for (int r = 0; r < count; r++) slots[static_cast<size_t>(r)].entry = first + r;
  return slots;
}

// Rows whose slot still holds their entry, i.e. rows a render would not reread.
int hits(const std::vector<Slot>& slots, const int first) {
  int found = 0;
  for (int r = 0; r < static_cast<int>(slots.size()); r++) {
    if (slots[static_cast<size_t>(r)].entry == first + r) found++;
  }
  return found;
}

}  // namespace

TEST(LibraryRowSlots, SameWindowKeepsEveryRow) {
  auto slots = window(10, 9);
  alignRowSlots(slots, 10, 10);
  EXPECT_EQ(hits(slots, 10), 9);
}

TEST(LibraryRowSlots, ScrollingKeepsTheOverlap) {
  auto slots = window(10, 9);
  alignRowSlots(slots, 10, 11);
  EXPECT_EQ(hits(slots, 11), 8);
  EXPECT_EQ(slots[8].entry, 10);  // scrolled out; its tag misses entry 19

  slots = window(10, 9);
  alignRowSlots(slots, 10, 7);
  EXPECT_EQ(hits(slots, 7), 6);
  for (int r = 0; r < 3; r++) EXPECT_NE(slots[static_cast<size_t>(r)].entry, 7 + r);
}

TEST(LibraryRowSlots, PageJumpsReuseNothingAndCorruptNothing) {
  for (const int first : {19, 1, 100, -5}) {
    auto slots = window(10, 9);
    alignRowSlots(slots, 10, first);
    EXPECT_EQ(hits(slots, first), 0) << first;
    EXPECT_EQ(slots.size(), 9u);
  }
}

TEST(LibraryRowSlots, EmptyWindowIsANoOp) {
  std::vector<Slot> slots;
  alignRowSlots(slots, 0, 3);
  EXPECT_TRUE(slots.empty());
}
