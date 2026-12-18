#include <gtest/gtest.h>

#include "activities/reader/GrayPassSkip.h"

TEST(GrayPassSkip, PageWithNothingQueuedKeepsItsGrays) {
  PageTurnQueue turns;
  EXPECT_FALSE(skipGrayPassForQueuedTurn(true, turns));
}

// Each press lands while the page before it is on its B/W waveform.
TEST(GrayPassSkip, BurstKeepsGraysOnlyOnItsLastPage) {
  PageTurnQueue turns;
  turns.push(true);
  EXPECT_TRUE(skipGrayPassForQueuedTurn(true, turns));
  EXPECT_EQ(turns.pop(), 1);
  turns.push(true);
  EXPECT_TRUE(skipGrayPassForQueuedTurn(true, turns));
  EXPECT_EQ(turns.pop(), 1);
  EXPECT_FALSE(skipGrayPassForQueuedTurn(true, turns));
}

TEST(GrayPassSkip, CancelledOrClearedTurnKeepsTheGrays) {
  PageTurnQueue turns;
  turns.push(true);
  turns.push(false);
  EXPECT_FALSE(skipGrayPassForQueuedTurn(true, turns));
  turns.push(false);
  turns.clear();
  EXPECT_FALSE(skipGrayPassForQueuedTurn(true, turns));
}

TEST(GrayPassSkip, BackwardTurnSkipsToo) {
  PageTurnQueue turns;
  turns.push(false);
  EXPECT_TRUE(skipGrayPassForQueuedTurn(true, turns));
}

// Image pages, the X3 base waveform and the fading fix display their base another way.
TEST(GrayPassSkip, OnlyTheAsyncBaseSkips) {
  PageTurnQueue turns;
  turns.push(true);
  turns.push(true);
  EXPECT_FALSE(skipGrayPassForQueuedTurn(false, turns));
}
