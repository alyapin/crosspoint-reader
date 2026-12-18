#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "util/PerfTrace.h"

using perftrace::Kind;
using perftrace::Ring;
using perftrace::Row;

namespace {
Row rowAt(const uint32_t inputMs) {
  Row r;
  r.inputMs = inputMs;
  return r;
}

std::string format(const Row& r) {
  char buf[160];
  const size_t n = perftrace::formatRow(buf, sizeof(buf), r);
  return std::string(buf, n);
}

// Commas in a line: one fewer than its fields.
int commas(const std::string& s) { return static_cast<int>(std::count(s.begin(), s.end(), ',')); }
}  // namespace

TEST(PerfTraceRing, KeepsOrder) {
  Ring<4> ring;
  Row out;
  EXPECT_FALSE(ring.pop(out));
  for (uint32_t t = 1; t <= 3; t++) ring.push(rowAt(t));
  EXPECT_EQ(ring.size(), 3u);
  for (uint32_t t = 1; t <= 3; t++) {
    ASSERT_TRUE(ring.pop(out));
    EXPECT_EQ(out.inputMs, t);
  }
  EXPECT_FALSE(ring.pop(out));
  EXPECT_EQ(ring.size(), 0u);
}

// A reader that turns faster than it idles keeps the newest rows.
TEST(PerfTraceRing, FullDropsOldest) {
  Ring<3> ring;
  for (uint32_t t = 1; t <= 5; t++) ring.push(rowAt(t));
  EXPECT_EQ(ring.size(), 3u);
  Row out;
  for (uint32_t t = 3; t <= 5; t++) {
    ASSERT_TRUE(ring.pop(out));
    EXPECT_EQ(out.inputMs, t);
  }
  EXPECT_FALSE(ring.pop(out));
}

TEST(PerfTraceRing, WrapsAfterDraining) {
  Ring<2> ring;
  Row out;
  for (uint32_t t = 1; t <= 7; t++) {
    ring.push(rowAt(t));
    ASSERT_TRUE(ring.pop(out));
    EXPECT_EQ(out.inputMs, t);
  }
  EXPECT_EQ(ring.size(), 0u);
}

TEST(PerfTraceCsv, TurnRow) {
  Row r;
  r.kind = Kind::Turn;
  r.half = false;
  r.mhz = 160;
  r.inputMs = 1000;
  r.startMs = 1012;
  r.load = 9;
  r.prewarm = 31;
  r.bw = 48;
  r.display = 40;
  r.wait = 410;
  r.gray = 95;
  r.grayShow = 230;
  r.cleanup = 39;
  r.save = 22;
  r.glassMs = 1900;
  EXPECT_EQ(format(r), "turn,1000,1012,9,31,48,40,410,95,230,39,22,900,fast,160\n");
}

// Open rows count from reader entry, wake rows from boot (0).
TEST(PerfTraceCsv, OpenAndWakeRows) {
  Row r;
  r.kind = Kind::Open;
  r.half = true;
  r.inputMs = 5000;
  r.startMs = 5600;
  r.glassMs = 7300;
  EXPECT_EQ(format(r), "open,5000,5600,0,0,0,0,0,0,0,0,0,2300,half,0\n");
  r.kind = Kind::Wake;
  r.inputMs = 0;
  EXPECT_EQ(format(r), "wake,0,5600,0,0,0,0,0,0,0,0,0,7300,half,0\n");
}

TEST(PerfTraceCsv, RowMatchesHeader) {
  Row r;
  r.inputMs = UINT32_MAX;
  r.startMs = UINT32_MAX;
  r.glassMs = UINT32_MAX;
  r.load = r.prewarm = r.bw = r.display = r.wait = r.gray = r.grayShow = r.cleanup = r.save = UINT32_MAX;
  r.mhz = UINT16_MAX;
  const std::string line = format(r);
  ASSERT_FALSE(line.empty());
  EXPECT_EQ(line.back(), '\n');
  EXPECT_EQ(commas(line), commas(perftrace::CSV_HEADER));
}

// A glass time before the input (clock wrap, missing stage) prints 0, not a huge number.
TEST(PerfTraceCsv, GlassNeverNegative) {
  Row r;
  r.inputMs = 2000;
  r.glassMs = 1500;
  EXPECT_EQ(format(r), "turn,2000,0,0,0,0,0,0,0,0,0,0,0,fast,0\n");
}

TEST(PerfTraceCsv, TooSmallBufferWritesNothing) {
  char buf[8];
  EXPECT_EQ(perftrace::formatRow(buf, sizeof(buf), Row{}), 0u);
}
