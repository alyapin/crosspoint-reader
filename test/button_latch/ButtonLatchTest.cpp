#include <gtest/gtest.h>

#include "hal/ButtonLatch.h"

namespace {
constexpr uint8_t CONFIRM = 1u << 1;
constexpr uint8_t DOWN = 1u << 5;
}  // namespace

TEST(ButtonLatch, ClickThatEndedBeforeTheNextUpdateIsReportedOnce) {
  ButtonLatch latch;
  latch.latch(CONFIRM, CONFIRM);
  EXPECT_EQ(latch.settle(0, false), CONFIRM);
  EXPECT_EQ(latch.settle(0, false), 0);
}

TEST(ButtonLatch, ClickThatEndsDuringTheDebounceIsReportedOnceItSettles) {
  ButtonLatch latch;
  latch.latch(DOWN, DOWN);
  EXPECT_EQ(latch.settle(0, true), 0);
  EXPECT_EQ(latch.settle(0, false), DOWN);
}

TEST(ButtonLatch, PressTheDebounceCommitsTakesTheUsualPath) {
  ButtonLatch latch;
  latch.latch(CONFIRM, CONFIRM);
  EXPECT_EQ(latch.settle(0, true), 0);
  EXPECT_EQ(latch.settle(CONFIRM, false), 0);
  // Its release later is the debounce's own edge, never a second click.
  EXPECT_EQ(latch.settle(0, false), 0);
}

TEST(ButtonLatch, OnlyButtonsClosedInBothSamplesCount) {
  ButtonLatch latch;
  latch.latch(CONFIRM, 0);
  EXPECT_EQ(latch.settle(0, false), 0);
  latch.latch(CONFIRM | DOWN, DOWN);
  EXPECT_EQ(latch.settle(0, false), DOWN);
}

TEST(ButtonLatch, ReportsNothingWithoutALatch) {
  ButtonLatch latch;
  EXPECT_EQ(latch.settle(0, false), 0);
  EXPECT_EQ(latch.settle(CONFIRM, false), 0);
}
