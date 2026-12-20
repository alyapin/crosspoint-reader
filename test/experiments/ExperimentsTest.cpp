#include <gtest/gtest.h>

#include <vector>

#include "components/setka/RefreshBudget.h"
#include "util/Experiments.h"

namespace {
constexpr uint32_t kFrameSize = 48000;

std::vector<uint8_t> frame() {
  std::vector<uint8_t> bytes(kFrameSize);
  for (uint32_t i = 0; i < kFrameSize; ++i) bytes[i] = static_cast<uint8_t>(i * 31 + 7);
  return bytes;
}

struct Relaxed : setka::RefreshBudget {
  Relaxed() : RefreshBudget(6, 20) {
    screenChange();
    setLimits(experiments::kRelaxedScreensPerHalf, experiments::kRelaxedUpdatesPerHalf);
  }
};
}  // namespace

static_assert(!experiments::on(experiments::HomeWithoutHalf) && !experiments::on(experiments::FastBookOpen) &&
              !experiments::on(experiments::FastWake) && !experiments::on(experiments::RelaxedCadence));
static_assert(sizeof(experiments::FrameSeal) == 16);
static_assert(experiments::sleepSerial() == 0);

TEST(FrameSeal, MatchesTheFrameItSealed) {
  const auto bytes = frame();
  const auto seal = experiments::sealFrame(bytes.data(), kFrameSize, 7);
  EXPECT_TRUE(experiments::sealMatches(seal, bytes.data(), kFrameSize, 7));
}

TEST(FrameSeal, RejectsAChangedByte) {
  auto bytes = frame();
  const auto seal = experiments::sealFrame(bytes.data(), kFrameSize, 7);
  bytes[kFrameSize / 2] ^= 0x01;
  EXPECT_FALSE(experiments::sealMatches(seal, bytes.data(), kFrameSize, 7));
}

TEST(FrameSeal, RejectsAnotherSize) {
  const auto bytes = frame();
  const auto seal = experiments::sealFrame(bytes.data(), kFrameSize - 100, 7);
  EXPECT_FALSE(experiments::sealMatches(seal, bytes.data(), kFrameSize, 7));
}

TEST(FrameSeal, RejectsAFrameFromAnotherSleep) {
  const auto bytes = frame();
  const auto seal = experiments::sealFrame(bytes.data(), kFrameSize, 7);
  EXPECT_FALSE(experiments::sealMatches(seal, bytes.data(), kFrameSize, 8));
}

TEST(FrameSeal, RejectsAMissingTrailer) {
  const auto bytes = frame();
  EXPECT_FALSE(experiments::sealMatches(experiments::FrameSeal{}, bytes.data(), kFrameSize, 7));
  auto seal = experiments::sealFrame(bytes.data(), kFrameSize, 7);
  seal.magic = 0;
  EXPECT_FALSE(experiments::sealMatches(seal, bytes.data(), kFrameSize, 7));
}

TEST(RelaxedCadence, HalfEveryTwelfthScreenChange) {
  Relaxed budget;
  for (int round = 0; round < 2; ++round) {
    for (int i = 1; i < 12; ++i) EXPECT_FALSE(budget.screenChange()) << round << ":" << i;
    EXPECT_TRUE(budget.screenChange()) << round;
  }
}

TEST(RelaxedCadence, HalfAfterFortyUpdates) {
  Relaxed budget;
  for (int i = 0; i < 40; ++i) EXPECT_FALSE(budget.update()) << i;
  EXPECT_TRUE(budget.update());
}

TEST(RelaxedCadence, ResidueStillForcesHalf) {
  Relaxed budget;
  budget.noteResidue();
  EXPECT_TRUE(budget.screenChange());
}

TEST(RelaxedCadence, TurningItOffRestoresSixScreens) {
  Relaxed budget;
  for (int i = 0; i < 7; ++i) EXPECT_FALSE(budget.screenChange()) << i;
  budget.setLimits(6, 20);
  EXPECT_TRUE(budget.screenChange());
  for (int i = 1; i < 6; ++i) EXPECT_FALSE(budget.screenChange()) << i;
  EXPECT_TRUE(budget.screenChange());
}

TEST(HomeWithoutHalf, ClearedResidueLeavesTheFirstScreenFast) {
  setka::RefreshBudget budget(6, 20);
  budget.clearResidue();
  EXPECT_FALSE(budget.screenChange());
  budget.noteResidue();
  budget.clearResidue();
  EXPECT_FALSE(budget.screenChange());
}
