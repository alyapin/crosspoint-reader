#include <gtest/gtest.h>

#include "hal/ButtonLatch.h"

namespace {
constexpr uint8_t CONFIRM = 1u << 1;
constexpr uint8_t DOWN = 1u << 5;
}  // namespace

TEST(ButtonLatch, ClickThatEndedBeforeTheNextUpdateIsReportedOnce) {
  ButtonLatch latch;
  latch.latch(CONFIRM, CONFIRM, 0);
  EXPECT_EQ(latch.settle(0, false), CONFIRM);
  EXPECT_EQ(latch.settle(0, false), 0);
}

TEST(ButtonLatch, ClickThatEndsDuringTheDebounceIsReportedOnceItSettles) {
  ButtonLatch latch;
  latch.latch(DOWN, DOWN, 0);
  EXPECT_EQ(latch.settle(0, true), 0);
  EXPECT_EQ(latch.settle(0, false), DOWN);
}

TEST(ButtonLatch, PressTheDebounceCommitsTakesTheUsualPath) {
  ButtonLatch latch;
  latch.latch(CONFIRM, CONFIRM, 0);
  EXPECT_EQ(latch.settle(0, true), 0);
  EXPECT_EQ(latch.settle(CONFIRM, false), 0);
  // Its release later is the debounce's own edge, never a second click.
  EXPECT_EQ(latch.settle(0, false), 0);
}

TEST(ButtonLatch, OnlyButtonsClosedInBothSamplesCount) {
  ButtonLatch latch;
  latch.latch(CONFIRM, 0, 0);
  EXPECT_EQ(latch.settle(0, false), 0);
  latch.latch(CONFIRM | DOWN, DOWN, 0);
  EXPECT_EQ(latch.settle(0, false), DOWN);
}

TEST(ButtonLatch, ButtonAlreadyHeldReportsOnlyItsOwnRelease) {
  ButtonLatch latch;
  latch.latch(DOWN, DOWN, DOWN);
  EXPECT_EQ(latch.settle(DOWN, true), 0);
  EXPECT_EQ(latch.settle(0, false), 0);
}

TEST(ButtonLatch, ReportsNothingWithoutALatch) {
  ButtonLatch latch;
  EXPECT_EQ(latch.settle(0, false), 0);
  EXPECT_EQ(latch.settle(CONFIRM, false), 0);
}

TEST(ButtonLatch, PlainGpioKeysMapToInputManagerButtonBits) {
  // X4 Pro: {back, confirm, left, right, up, down} = {-, -, -, -, GPIO0, GPIO7}.
  const int8_t pins[] = {-1, -1, -1, -1, 0, 7};
  int reads = 0;
  const auto closed = [&reads](const int8_t low) {
    return [&reads, low](const int8_t pin) {
      reads++;
      return pin == low;
    };
  };
  EXPECT_EQ(digitalKeyBits(pins, closed(7)), DOWN);
  EXPECT_EQ(digitalKeyBits(pins, closed(0)), 1u << 4);
  EXPECT_EQ(digitalKeyBits(pins, closed(5)), 0);
  // Unassigned pins are never read.
  EXPECT_EQ(reads, 6);
}

TEST(ButtonLatch, QuickPageKeyPressStoppingWorkTurnsOnce) {
  const int8_t pins[] = {-1, -1, -1, -1, 0, 7};
  const auto downKey = [](const int8_t pin) { return pin == 7; };
  ButtonLatch latch;
  latch.latch(digitalKeyBits(pins, downKey), digitalKeyBits(pins, downKey), 0);
  // The key opened before the loop resumed: the debounce never saw it.
  EXPECT_EQ(latch.settle(0, false), DOWN);
  EXPECT_EQ(latch.settle(0, false), 0);
}
