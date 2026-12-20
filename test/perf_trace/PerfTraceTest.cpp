#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "util/PerfTrace.h"

using perftrace::Kind;
using perftrace::Mode;
using perftrace::Ring;
using perftrace::Row;
using perftrace::TurnInput;

namespace {
Row rowAt(const uint32_t inputMs) {
  Row r;
  r.inputMs = inputMs;
  return r;
}

std::string format(const Row& r) {
  char buf[perftrace::LINE_BYTES];
  const size_t n = perftrace::formatRow(buf, sizeof(buf), r);
  return std::string(buf, n);
}

// Commas in a line: one fewer than its fields.
int commas(const std::string& s) { return static_cast<int>(std::count(s.begin(), s.end(), ',')); }

// Takes the front row's inputMs off the ring; 0 when empty.
uint32_t popInput(Ring<4>& ring) {
  const Row* row = ring.front();
  if (!row) return 0;
  const uint32_t t = row->inputMs;
  ring.dropFront();
  return t;
}

// The CSV on the card; writes past `room` bytes come up short, as on a full or pulled card.
struct FakeFile {
  std::string data;
  size_t room = SIZE_MAX;
  bool truncateFails = false;
  size_t fileSize() const { return data.size(); }
  size_t write(const void* buf, const size_t n) {
    const size_t k = std::min(n, room);
    data.append(static_cast<const char*>(buf), k);
    room -= k;
    return k;
  }
  bool truncate(const uint64_t length) {
    if (truncateFails) return false;
    data.resize(length);
    return true;
  }
};

size_t lines(const std::string& s) { return static_cast<size_t>(std::count(s.begin(), s.end(), '\n')); }
}  // namespace

TEST(PerfTraceRing, KeepsOrder) {
  Ring<4> ring;
  EXPECT_EQ(ring.front(), nullptr);
  for (uint32_t t = 1; t <= 3; t++) ring.push(rowAt(t));
  EXPECT_EQ(ring.size(), 3u);
  for (uint32_t t = 1; t <= 3; t++) EXPECT_EQ(popInput(ring), t);
  EXPECT_EQ(ring.front(), nullptr);
  EXPECT_EQ(ring.size(), 0u);
}

// A reader that turns faster than it idles keeps the newest rows.
TEST(PerfTraceRing, FullDropsOldest) {
  Ring<4> ring;
  for (uint32_t t = 1; t <= 6; t++) ring.push(rowAt(t));
  EXPECT_EQ(ring.size(), 4u);
  for (uint32_t t = 3; t <= 6; t++) EXPECT_EQ(popInput(ring), t);
  EXPECT_EQ(ring.front(), nullptr);
}

TEST(PerfTraceRing, WrapsAfterDraining) {
  Ring<4> ring;
  for (uint32_t t = 1; t <= 9; t++) {
    ring.push(rowAt(t));
    EXPECT_EQ(popInput(ring), t);
  }
  EXPECT_EQ(ring.size(), 0u);
}

TEST(PerfTraceCsv, TurnRow) {
  Row r;
  r.kind = Kind::Turn;
  r.mode = Mode::Fast;
  r.mhz = 160;
  r.spiMhz = 16;
  r.panel = "SSD1677";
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
  EXPECT_EQ(format(r), "turn,1000,1012,9,31,48,40,410,95,230,39,22,900,fast,160,16,SSD1677,\n");
}

// Open rows count from reader entry, wake rows from boot (0).
TEST(PerfTraceCsv, OpenAndWakeRows) {
  Row r;
  r.kind = Kind::Open;
  r.mode = Mode::Half;
  r.inputMs = 5000;
  r.startMs = 5600;
  r.glassMs = 7300;
  EXPECT_EQ(format(r), "open,5000,5600,0,0,0,0,0,0,0,0,0,2300,half,0,0,,\n");
  r.kind = Kind::Wake;
  r.inputMs = 0;
  EXPECT_EQ(format(r), "wake,0,5600,0,0,0,0,0,0,0,0,0,7300,half,0,0,,\n");
}

TEST(PerfTraceCsv, RowMatchesHeader) {
  Row r;
  r.inputMs = UINT32_MAX;
  r.startMs = UINT32_MAX;
  r.glassMs = UINT32_MAX;
  r.load = r.prewarm = r.bw = r.display = r.wait = r.gray = r.grayShow = r.cleanup = r.save = UINT32_MAX;
  r.mhz = r.spiMhz = UINT16_MAX;
  r.panel = "UC8279C";
  r.kind = Kind::Screen;
  r.mode = Mode::Full;
  std::memset(r.name, 'x', sizeof(r.name) - 1);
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
  EXPECT_EQ(format(r), "turn,2000,0,0,0,0,0,0,0,0,0,0,0,fast,0,0,,\n");
}

// A screen row counts from the screen change; bw is the drawing before the refresh.
TEST(PerfTraceCsv, ScreenRow) {
  perftrace::Frame f;
  std::strcpy(f.name, "Home");
  f.visit = 3;
  f.inputMs = 1000;
  f.startMs = 1100;
  const perftrace::Displays d{1, 1150, 760, Mode::Fast};
  EXPECT_EQ(format(perftrace::screenRow(f, d, 1920)), "screen,1000,1100,0,0,50,760,0,0,0,0,0,920,fast,0,0,,Home\n");
}

// Boot stages telescope from the storage mount start to the end of setup, the display and fonts stage
// split into its parts; display, glass and mode come from the first frame.
TEST(PerfTraceCsv, BootRow) {
  perftrace::Frame f;
  std::strcpy(f.name, "Reader");
  f.startMs = 900;
  Row frame = perftrace::screenRow(f, {2, 950, 1930, Mode::Half}, 2900);
  frame.mhz = 240;
  frame.spiMhz = 16;
  frame.panel = "UC8179";
  const perftrace::Boot boot{"power", 120, 85, 300, 210, 190, 60, 20, 30, 100};
  EXPECT_EQ(format(perftrace::bootRow(boot, frame)),
            "boot,0,120,85,300,210,1930,190,60,20,30,100,2900,half,240,16,UC8179,power\n");
}

TEST(PerfTraceCsv, LongNameIsCut) {
  perftrace::Frame f;
  std::snprintf(f.name, sizeof(f.name), "%s", "EpubReaderPercentSelection");
  const Row r = perftrace::screenRow(f, {1, 0, 0, Mode::Full}, 0);
  EXPECT_STREQ(r.name, "EpubReaderPercentSelect");
  EXPECT_EQ(format(r), "screen,0,0,0,0,0,0,0,0,0,0,0,0,full,0,0,,EpubReaderPercentSelect\n");
}

TEST(PerfTraceCsv, TooSmallBufferWritesNothing) {
  char buf[8];
  EXPECT_EQ(perftrace::formatRow(buf, sizeof(buf), Row{}), 0u);
}

TEST(PerfTraceAppend, HeaderOnlyIntoAnEmptyFile) {
  Ring<4> ring;
  size_t repairAt = perftrace::NO_REPAIR;
  ring.push(rowAt(1));
  FakeFile file;
  ASSERT_TRUE(perftrace::appendRows(file, ring, repairAt));
  ring.push(rowAt(2));
  ASSERT_TRUE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(file.data.rfind(perftrace::CSV_HEADER, 0), 0u);
  EXPECT_EQ(file.data.find(perftrace::CSV_HEADER, 1), std::string::npos);
  EXPECT_EQ(lines(file.data), 3u);
  EXPECT_EQ(ring.size(), 0u);
}

// A write that stops mid-line leaves the file at its last newline and the unwritten rows queued;
// the next flush appends them whole.
TEST(PerfTraceAppend, ShortWriteEndsAtANewline) {
  Ring<4> ring;
  size_t repairAt = perftrace::NO_REPAIR;
  for (uint32_t t = 1; t <= 3; t++) ring.push(rowAt(t));
  FakeFile file;
  file.room = std::strlen(perftrace::CSV_HEADER) + format(rowAt(1)).size() + 5;
  EXPECT_FALSE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(file.data.back(), '\n');
  EXPECT_EQ(lines(file.data), 2u);
  EXPECT_EQ(ring.size(), 2u);
  EXPECT_EQ(ring.front()->inputMs, 2u);

  file.room = SIZE_MAX;
  ASSERT_TRUE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(file.data, std::string(perftrace::CSV_HEADER) + format(rowAt(1)) + format(rowAt(2)) + format(rowAt(3)));
}

TEST(PerfTraceAppend, ShortHeaderLeavesTheFileEmpty) {
  Ring<4> ring;
  size_t repairAt = perftrace::NO_REPAIR;
  ring.push(rowAt(1));
  FakeFile file;
  file.room = 10;
  EXPECT_FALSE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_TRUE(file.data.empty());
  EXPECT_EQ(ring.size(), 1u);
}

// A pulled card fails the write and the cut-back too: the fragment's offset is kept and nothing
// lands after the fragment until a later cut succeeds.
TEST(PerfTraceAppend, FailedCutBlocksAppendsUntilRepaired) {
  Ring<4> ring;
  size_t repairAt = perftrace::NO_REPAIR;
  for (uint32_t t = 1; t <= 3; t++) ring.push(rowAt(t));
  const std::string good = std::string(perftrace::CSV_HEADER) + format(rowAt(1));
  FakeFile file;
  file.room = good.size() + 5;
  file.truncateFails = true;
  EXPECT_FALSE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(repairAt, good.size());

  file.room = SIZE_MAX;
  const std::string fragment = file.data;
  EXPECT_FALSE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(file.data, fragment);
  EXPECT_EQ(ring.size(), 2u);

  file.truncateFails = false;
  ASSERT_TRUE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(repairAt, perftrace::NO_REPAIR);
  EXPECT_EQ(file.data, good + format(rowAt(2)) + format(rowAt(3)));
}

// A fragment that pushes the file past the rotation size stays in place until its cut succeeds;
// only then may the next flush rotate the (now clean) file.
TEST(PerfTraceAppend, PendingCutHoldsRotation) {
  Ring<4> ring;
  size_t repairAt = perftrace::NO_REPAIR;
  ring.push(rowAt(1));
  FakeFile file;
  file.data = perftrace::CSV_HEADER;
  file.data.resize(perftrace::MAX_CSV_BYTES - 10, 'x');
  file.data.back() = '\n';
  const std::string good = file.data;
  EXPECT_FALSE(perftrace::rotateDue(file.fileSize(), repairAt));

  file.room = 30;
  file.truncateFails = true;
  EXPECT_FALSE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_GT(file.fileSize(), perftrace::MAX_CSV_BYTES);
  EXPECT_EQ(repairAt, good.size());
  EXPECT_FALSE(perftrace::rotateDue(file.fileSize(), repairAt));

  file.room = SIZE_MAX;
  file.truncateFails = false;
  ASSERT_TRUE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_EQ(file.data, good + format(rowAt(1)));
  EXPECT_TRUE(perftrace::rotateDue(file.fileSize(), repairAt));
}

// A perf.csv begun by a build with fewer columns is rotated out, so every row in perf.csv matches the header.
TEST(PerfTraceAppend, OlderHeaderRotatesOut) {
  // flush() reads the head with readFileToBuffer(CSV_PATH, head, sizeof(CSV_HEADER)).
  const auto head = [](const FakeFile& f) { return f.data.substr(0, sizeof(perftrace::CSV_HEADER) - 1); };
  Ring<4> ring;
  size_t repairAt = perftrace::NO_REPAIR;
  FakeFile file;
  file.data =
      "kind,input_ms,start_ms,load,prewarm,bw,display,wait,gray,gray_show,cleanup,save,glass,mode,mhz\n"
      "turn,1000,1012,9,31,48,40,410,95,230,39,22,900,fast,160\n";
  ASSERT_TRUE(perftrace::rotateDue(file.fileSize(), repairAt, head(file).c_str()));
  file = FakeFile{};  // renamed to perf.old.csv; a fresh perf.csv opens
  EXPECT_FALSE(perftrace::rotateDue(file.fileSize(), repairAt, head(file).c_str()));

  ring.push(rowAt(1));
  ring.push(rowAt(2));
  ASSERT_TRUE(perftrace::appendRows(file, ring, repairAt));
  EXPECT_FALSE(perftrace::rotateDue(file.fileSize(), repairAt, head(file).c_str()));
  EXPECT_EQ(file.data.rfind(perftrace::CSV_HEADER, 0), 0u);
  EXPECT_EQ(lines(file.data), 3u);
  for (size_t start = 0, end; (end = file.data.find('\n', start)) != std::string::npos; start = end + 1) {
    EXPECT_EQ(commas(file.data.substr(start, end - start)), commas(perftrace::CSV_HEADER));
  }
}

// The first painted frame after boot closes the boot row, once; a frame that refreshed nothing does not count.
TEST(PerfTraceFrames, FirstSinceBootOnce) {
  perftrace::Frames frames;
  EXPECT_FALSE(frames.firstSinceBoot({0, 0, 0, Mode::Fast}));
  EXPECT_TRUE(frames.firstSinceBoot({1, 0, 0, Mode::Fast}));
  EXPECT_FALSE(frames.firstSinceBoot({1, 0, 0, Mode::Fast}));
}

// Each screen visit after the boot screen (visit 0, the boot row's) gives one row; later frames of
// the visit (cursor moves) and the book reader's frames give none.
TEST(PerfTraceFrames, FirstOfEachVisit) {
  perftrace::Frames frames;
  const perftrace::Displays shown{1, 0, 0, Mode::Fast};
  perftrace::Frame f;
  EXPECT_FALSE(frames.firstOfVisit(f, shown));
  f.visit = 1;
  EXPECT_FALSE(frames.firstOfVisit(f, {0, 0, 0, Mode::Fast}));
  EXPECT_TRUE(frames.firstOfVisit(f, shown));
  EXPECT_FALSE(frames.firstOfVisit(f, shown));
  f.visit = 2;
  f.reader = true;
  EXPECT_FALSE(frames.firstOfVisit(f, shown));
  f.visit = 3;
  f.reader = false;
  EXPECT_TRUE(frames.firstOfVisit(f, shown));
}

TEST(PerfTraceInput, TurnPublishesItsPress) {
  TurnInput input;
  input.queued(100, true);
  input.applied(true);
  EXPECT_EQ(input.take(), 100u);
  EXPECT_EQ(input.take(), 0u);
}

// Previous on the first page: the turn fails and the redraw answers no press.
TEST(PerfTraceInput, FailedTurnPublishesNothing) {
  TurnInput input;
  input.queued(100, true);
  input.applied(false);
  EXPECT_EQ(input.take(), 0u);
  input.applied(true);
  EXPECT_EQ(input.take(), 0u);
}

// Presses during a refresh queue up and belong to the page rendered after it.
TEST(PerfTraceInput, PressDuringRefreshGoesToTheNextPage) {
  TurnInput input;
  input.queued(100, true);
  input.applied(true);
  EXPECT_EQ(input.take(), 100u);  // render of the first page starts
  input.queued(150, true);        // pressed while it refreshes
  input.queued(170, false);
  input.applied(true);
  EXPECT_EQ(input.take(), 150u);
}

// Turns applied before their render starts share it; the oldest press counts.
TEST(PerfTraceInput, CoalescedTurnsKeepTheOldestPress) {
  TurnInput input;
  input.queued(100, true);
  input.applied(true);
  input.queued(120, true);
  input.applied(true);
  EXPECT_EQ(input.take(), 100u);
  EXPECT_EQ(input.take(), 0u);
}

// Opposite presses cancel; the next press starts a fresh stamp.
TEST(PerfTraceInput, CancelledQueueLendsNoTime) {
  TurnInput input;
  input.queued(100, true);
  input.queued(110, false);  // the queue is empty again
  input.queued(500, true);
  input.applied(true);
  EXPECT_EQ(input.take(), 500u);
}
