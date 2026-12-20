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

TEST(GrayPassSkip, TurnCancelledBeforeTheCheckKeepsTheGrays) {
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

// Next, then Prev while page N's gray pass was being skipped: no turn comes, so the page is drawn again.
TEST(GrayPassSkip, TurnCancelledAfterTheSkipRepaintsTheGrays) {
  PageTurnQueue turns;
  turns.push(true);
  ASSERT_TRUE(skipGrayPassForQueuedTurn(true, turns));
  turns.push(false);
  EXPECT_TRUE(repaintSkippedGrays(true, turns, false, false));
}

// Confirm cleared the queue and opened the toolbar: the repaint waits until the toolbar closes.
TEST(GrayPassSkip, ClearedQueueRepaintsOnceTheToolbarCloses) {
  PageTurnQueue turns;
  turns.push(true);
  turns.clear();
  EXPECT_FALSE(repaintSkippedGrays(true, turns, false, true));
  EXPECT_TRUE(repaintSkippedGrays(true, turns, false, false));
}

TEST(GrayPassSkip, NoRepaintWhileATurnIsComing) {
  PageTurnQueue turns;
  turns.push(true);
  EXPECT_FALSE(repaintSkippedGrays(true, turns, false, false));
  turns.clear();
  EXPECT_FALSE(repaintSkippedGrays(true, turns, true, false));
  EXPECT_FALSE(repaintSkippedGrays(false, turns, false, false));
}

// The UC8179's B/W base returns once its waveform is over, with both RAM planes on the page.
TEST(GrayPassSkip, Uc8179BlockingBaseSkips) {
  EXPECT_TRUE(grayPassSkippableBase(false, true, false));
  EXPECT_FALSE(grayPassSkippableBase(false, true, true));
}

TEST(GrayPassSkip, OtherBlockingBasesKeepTheirPass) {
  EXPECT_FALSE(grayPassSkippableBase(false, false, false));
  EXPECT_TRUE(grayPassSkippableBase(true, false, false));
}
