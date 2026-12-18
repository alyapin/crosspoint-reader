#include <gtest/gtest.h>

#include "util/RecentBookCache.h"

namespace {
struct Card {
  bool present = true;
  BookPosition position{42, 3, 10, false};
  int exists = 0;
  int loads = 0;

  bool refresh(RecentBookCache& cache, const uint32_t epoch, const bool wantPosition = true) {
    return cache.refresh(
        epoch, wantPosition,
        [&] {
          ++exists;
          return present;
        },
        [&] {
          ++loads;
          return position;
        });
  }
};
}  // namespace

TEST(RecentBookCache, ReadsTheCardOnceAnEpoch) {
  RecentBookCache cache;
  Card card;
  EXPECT_TRUE(card.refresh(cache, 1));
  EXPECT_TRUE(card.refresh(cache, 1));
  EXPECT_EQ(card.exists, 1);
  EXPECT_EQ(card.loads, 1);
  EXPECT_EQ(cache.position.percent, 42);
}

TEST(RecentBookCache, NewEpochReadsAgain) {
  RecentBookCache cache;
  Card card;
  card.refresh(cache, 1);
  card.present = false;
  EXPECT_FALSE(card.refresh(cache, 2));
  EXPECT_EQ(card.exists, 2);
  card.present = true;
  card.position.percent = 7;
  EXPECT_TRUE(card.refresh(cache, 3));
  EXPECT_EQ(card.loads, 2);
  EXPECT_EQ(cache.position.percent, 7);
}

TEST(RecentBookCache, MissingBookLoadsNoPosition) {
  RecentBookCache cache;
  Card card;
  card.present = false;
  EXPECT_FALSE(card.refresh(cache, 1));
  EXPECT_EQ(card.loads, 0);
}

TEST(RecentBookCache, PositionOnlyWhenWanted) {
  RecentBookCache cache;
  Card card;
  EXPECT_TRUE(card.refresh(cache, 1, false));
  EXPECT_EQ(card.loads, 0);
  card.refresh(cache, 1);
  EXPECT_EQ(card.exists, 1);
  EXPECT_EQ(card.loads, 1);
}

TEST(RecentBookCache, UnreadablePositionIsReadAgain) {
  RecentBookCache cache;
  Card card;
  card.position.unreadable = true;
  card.refresh(cache, 1);
  card.refresh(cache, 1);
  EXPECT_EQ(card.loads, 2);
}

TEST(RecentBookCache, ReaderPositionSkipsTheCard) {
  RecentBookCache cache;
  Card card;
  card.refresh(cache, 1);
  const BookPosition reader{80, 9, 10, false};
  cache.note(1, &reader);
  EXPECT_TRUE(card.refresh(cache, 1));
  EXPECT_EQ(card.exists, 1);
  EXPECT_EQ(card.loads, 1);
  EXPECT_EQ(cache.position.percent, 80);
  EXPECT_EQ(cache.position.chapter, 9);
}

TEST(RecentBookCache, ReaderPositionCountsForANewEpoch) {
  RecentBookCache cache;
  Card card;
  card.refresh(cache, 1);
  const BookPosition reader{80, 9, 10, false};
  cache.note(2, &reader);
  EXPECT_TRUE(card.refresh(cache, 2));
  EXPECT_EQ(card.exists, 1);
  EXPECT_EQ(cache.position.percent, 80);
}

TEST(RecentBookCache, NoReaderPositionReadsTheCard) {
  RecentBookCache cache;
  Card card;
  card.refresh(cache, 1);
  cache.note(1, nullptr);
  card.refresh(cache, 1);
  EXPECT_EQ(card.exists, 1);
  EXPECT_EQ(card.loads, 2);
}

TEST(RecentBookCache, ForgetLooksTheBookUpAgain) {
  RecentBookCache cache;
  Card card;
  card.refresh(cache, 1);
  cache.forget();
  card.refresh(cache, 1);
  EXPECT_EQ(card.exists, 2);
  EXPECT_EQ(card.loads, 2);
}
