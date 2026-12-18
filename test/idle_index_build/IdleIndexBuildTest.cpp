#include <gtest/gtest.h>

#include "util/IdleIndexBuild.h"

using Outcome = IdleIndexBuild::Outcome;

TEST(IdleIndexBuild, WaitsForHomeToBeIdleLongEnough) {
  IdleIndexBuild build;
  EXPECT_FALSE(build.due(1000 + IdleIndexBuild::IDLE_MS - 1, 1000, true));
  EXPECT_TRUE(build.due(1000 + IdleIndexBuild::IDLE_MS, 1000, true));
  EXPECT_FALSE(build.due(1000 + IdleIndexBuild::IDLE_MS, 1000, false));
}

TEST(IdleIndexBuild, TriesOncePerIdleStretch) {
  IdleIndexBuild build;
  for (const Outcome outcome : {Outcome::Built, Outcome::NotNeeded, Outcome::Interrupted, Outcome::Deferred}) {
    build.record(1000, outcome);
    EXPECT_FALSE(build.due(60000, 1000, true));
    // Input starts a new stretch, which gets its own attempt.
    EXPECT_FALSE(build.due(5000, 4000, true));
    EXPECT_TRUE(build.due(4000 + IdleIndexBuild::IDLE_MS, 4000, true));
  }
}

TEST(IdleIndexBuild, GivesUpAfterAFailureOfItsOwn) {
  IdleIndexBuild build;
  build.record(1000, Outcome::Failed);
  EXPECT_FALSE(build.due(60000, 1000, true));
  EXPECT_FALSE(build.due(90000, 50000, true));
}

TEST(IdleIndexBuild, SurvivesTheMillisWrap) {
  IdleIndexBuild build;
  const uint32_t last = UINT32_MAX - 500;
  EXPECT_FALSE(build.due(last + 1000, last, true));
  EXPECT_TRUE(build.due(last + IdleIndexBuild::IDLE_MS, last, true));
}

TEST(IdleIndexBuild, NeedsTheReaderBackgroundBuildHeap) {
  EXPECT_TRUE(IdleIndexBuild::heapAllows(IdleIndexBuild::MIN_FREE_HEAP, IdleIndexBuild::MIN_MAX_ALLOC));
  EXPECT_FALSE(IdleIndexBuild::heapAllows(IdleIndexBuild::MIN_FREE_HEAP - 1, IdleIndexBuild::MIN_MAX_ALLOC));
  EXPECT_FALSE(IdleIndexBuild::heapAllows(IdleIndexBuild::MIN_FREE_HEAP, IdleIndexBuild::MIN_MAX_ALLOC - 1));
}
