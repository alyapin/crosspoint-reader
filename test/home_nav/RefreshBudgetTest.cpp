#include <gtest/gtest.h>

#include "components/setka/RefreshBudget.h"

namespace {
constexpr int kScreens = 6;
constexpr int kUpdates = 20;

// A budget past the boot residue, its counts at zero.
struct Settled : setka::RefreshBudget {
  Settled() : RefreshBudget(kScreens, kUpdates) { screenChange(); }
};

// The UC8179 limits, set over the constructed ones before each paint.
struct Uc8179 : Settled {
  Uc8179() { setLimits(12, 40); }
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

TEST(RefreshBudget, Uc8179HalfEveryTwelfthScreenChange) {
  Uc8179 budget;
  for (int round = 0; round < 2; ++round) {
    for (int i = 1; i < 12; ++i) EXPECT_FALSE(budget.screenChange()) << round << ":" << i;
    EXPECT_TRUE(budget.screenChange()) << round;
  }
}

TEST(RefreshBudget, Uc8179HalfAfterFortyUpdates) {
  Uc8179 budget;
  for (int i = 0; i < 40; ++i) EXPECT_FALSE(budget.update()) << i;
  EXPECT_TRUE(budget.update());
}

TEST(RefreshBudget, ClearedResidueLeavesTheNextScreenFast) {
  Settled budget;
  budget.noteResidue();
  budget.clearResidue();
  EXPECT_FALSE(budget.screenChange());
}
