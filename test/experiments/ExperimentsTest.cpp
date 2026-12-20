#include <gtest/gtest.h>

#include <vector>

#include "util/Experiments.h"

namespace {
constexpr uint32_t kFrameSize = 48000;

std::vector<uint8_t> frame() {
  std::vector<uint8_t> bytes(kFrameSize);
  for (uint32_t i = 0; i < kFrameSize; ++i) bytes[i] = static_cast<uint8_t>(i * 31 + 7);
  return bytes;
}
}  // namespace

static_assert(experiments::FastWake == 4);
static_assert(!experiments::on(experiments::FastWake));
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
