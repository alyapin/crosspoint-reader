#include <gtest/gtest.h>

#include "components/setka/RefreshBudget.h"

namespace {
constexpr int kScreens = 6;
constexpr int kUpdates = 20;

// A budget past the boot residue, its counts at zero.
struct Settled : setka::RefreshBudget {
  Settled() : RefreshBudget(kScreens, kUpdates) { screenChange(); }
};
}  // namespace

TEST(RefreshBudget, FirstScreenAfterBootIsHalf) {
  setka::RefreshBudget budget{kScreens, kUpdates};
  EXPECT_TRUE(budget.screenChange());
  EXPECT_FALSE(budget.screenChange());
}

TEST(RefreshBudget, HalfEverySixthScreenChange) {
  Settled budget;
  for (int round = 0; round < 3; ++round) {
    for (int i = 1; i < kScreens; ++i) EXPECT_FALSE(budget.screenChange()) << round << ":" << i;
    EXPECT_TRUE(budget.screenChange()) << round;
  }
}

TEST(RefreshBudget, HalfAfterTwentyUpdates) {
  Settled budget;
  for (int i = 0; i < kUpdates; ++i) EXPECT_FALSE(budget.update()) << i;
  EXPECT_TRUE(budget.update());
  EXPECT_FALSE(budget.update());
}

TEST(RefreshBudget, ResidueForcesHalfOnce) {
  Settled budget;
  budget.noteResidue();
  EXPECT_TRUE(budget.screenChange());
  EXPECT_FALSE(budget.screenChange());
}

TEST(RefreshBudget, ResidueWaitsForAScreenChange) {
  Settled budget;
  budget.noteResidue();
  EXPECT_FALSE(budget.update());
  EXPECT_TRUE(budget.screenChange());
}

TEST(RefreshBudget, AnyHalfRestartsBothCounts) {
  Settled budget;
  for (int i = 1; i < kScreens; ++i) budget.screenChange();
  for (int i = 0; i < kUpdates; ++i) budget.update();
  EXPECT_TRUE(budget.half());
  for (int i = 1; i < kScreens; ++i) EXPECT_FALSE(budget.screenChange()) << i;
  for (int i = 0; i < kUpdates; ++i) EXPECT_FALSE(budget.update()) << i;
}

TEST(RefreshBudget, UpdateHalfRestartsTheScreenCount) {
  Settled budget;
  for (int i = 1; i < kScreens; ++i) budget.screenChange();
  for (int i = 0; i < kUpdates; ++i) budget.update();
  EXPECT_TRUE(budget.update());
  EXPECT_FALSE(budget.screenChange());
}
