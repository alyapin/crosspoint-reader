#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

#include "Epub/Epub/HtmlCacheFill.h"
#include "activities/reader/ChapterPrebuild.h"
#include "hal/InputWatch.h"

using chapter_prebuild::buildNextFirst;
using chapter_prebuild::END_PAGES;

TEST(ChapterPrebuild, BuildsTheNextChapterFirstOnTheLastPages) {
  EXPECT_FALSE(buildNextFirst(0, 10, false));
  EXPECT_FALSE(buildNextFirst(10 - END_PAGES - 1, 10, false));
  for (int page = 10 - END_PAGES; page < 10; page++) EXPECT_TRUE(buildNextFirst(page, 10, false)) << page;
}

TEST(ChapterPrebuild, ShortChapterIsAllEnd) {
  for (int page = 0; page < END_PAGES; page++) EXPECT_TRUE(buildNextFirst(page, END_PAGES, false)) << page;
  EXPECT_TRUE(buildNextFirst(0, 1, false));
}

TEST(ChapterPrebuild, NotWhenTheNextChapterIsLaidOutOrThisOneIsEmpty) {
  EXPECT_FALSE(buildNextFirst(9, 10, true));
  EXPECT_FALSE(buildNextFirst(0, 0, false));
}

TEST(InputWatch, QuietLineAndOpenContactsSeeNothing) {
  InputWatch watch;
  watch.arm(true, 1);
  EXPECT_FALSE(watch.poll(false, 1));
  EXPECT_FALSE(watch.poll(false, 1));
  EXPECT_FALSE(watch.seen());
}

TEST(InputWatch, ClosedContactStops) {
  InputWatch watch;
  watch.arm(true, 1);
  EXPECT_TRUE(watch.poll(true, 1));
}

TEST(InputWatch, TouchLineOffItsRestLevelStopsEitherWay) {
  InputWatch high;
  high.arm(true, 1);
  EXPECT_TRUE(high.poll(false, 0));
  InputWatch low;
  low.arm(true, 0);
  EXPECT_TRUE(low.poll(false, 1));
}

TEST(InputWatch, LineIsIgnoredWithoutATouchController) {
  InputWatch watch;
  watch.arm(false, 0);
  EXPECT_FALSE(watch.poll(false, 1));
  EXPECT_TRUE(watch.poll(true, 0));
}

TEST(InputWatch, PressStaysSeenUntilArmedAgain) {
  InputWatch watch;
  watch.arm(true, 1);
  ASSERT_TRUE(watch.poll(false, 0));
  // A short INT pulse or click is over by the next poll.
  EXPECT_TRUE(watch.poll(false, 1));
  EXPECT_TRUE(watch.seen());
  watch.arm(true, 1);
  EXPECT_FALSE(watch.seen());
  EXPECT_FALSE(watch.poll(false, 1));
}

TEST(InputWatch, UnreadReportStopsWhenTheLineIsBetweenPulses) {
  InputWatch watch;
  watch.arm(true, 1, true);
  bool pending = false;
  int asks = 0;
  const auto ask = [&] {
    asks++;
    return pending;
  };
  EXPECT_FALSE(watch.poll(false, 1, 100, ask));
  pending = true;
  EXPECT_TRUE(watch.poll(false, 1, 100 + InputWatch::REPORT_POLL_MS, ask));
  EXPECT_EQ(asks, 2);
  // Read by update() later, the report no longer shows, but the press stays seen.
  pending = false;
  EXPECT_TRUE(watch.poll(false, 1, 200, ask));
  EXPECT_EQ(asks, 2);
}

TEST(InputWatch, ControllerIsAskedAtMostEveryReportPoll) {
  InputWatch watch;
  watch.arm(true, 1, true);
  int asks = 0;
  const auto ask = [&] {
    asks++;
    return false;
  };
  EXPECT_FALSE(watch.poll(false, 1, 1000, ask));
  EXPECT_FALSE(watch.poll(false, 1, 1000 + InputWatch::REPORT_POLL_MS - 1, ask));
  EXPECT_EQ(asks, 1);
  EXPECT_FALSE(watch.poll(false, 1, 1000 + InputWatch::REPORT_POLL_MS, ask));
  EXPECT_EQ(asks, 2);
  // The first poll after arming asks again, whenever the last ask was.
  watch.arm(true, 1, true);
  EXPECT_FALSE(watch.poll(false, 1, 1000 + InputWatch::REPORT_POLL_MS, ask));
  EXPECT_EQ(asks, 3);
}

TEST(InputWatch, ControllerIsNotAskedWhenAnotherSignalStopsOrWithoutReports) {
  int asks = 0;
  const auto ask = [&] {
    asks++;
    return true;
  };
  InputWatch watch;
  watch.arm(true, 1, true);
  EXPECT_TRUE(watch.poll(true, 1, 0, ask));
  watch.arm(true, 1, true);
  EXPECT_TRUE(watch.poll(false, 0, 0, ask));
  EXPECT_EQ(asks, 0);
  InputWatch noReports;
  noReports.arm(false, 0);
  EXPECT_FALSE(noReports.poll(false, 0, 0, ask));
  EXPECT_EQ(asks, 0);
}

TEST(InputWatch, MillisWrapStillAsks) {
  InputWatch watch;
  watch.arm(true, 1, true);
  int asks = 0;
  const auto ask = [&] {
    asks++;
    return false;
  };
  watch.poll(false, 1, UINT32_MAX - 1, ask);
  watch.poll(false, 1, InputWatch::REPORT_POLL_MS, ask);
  EXPECT_EQ(asks, 2);
}

namespace {

class FakeFs;

class FakeFile : public Print {
  friend class FakeFs;

 public:
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* data, size_t size) override {
    if (!out) return 0;
    const size_t room = writeLimit > out->size() ? writeLimit - out->size() : 0;
    const size_t n = size < room ? size : room;
    out->append(reinterpret_cast<const char*>(data), n);
    return n;
  }
  size_t size() { return out ? out->size() : 0; }
  bool close() {
    out = nullptr;
    return true;
  }

 private:
  std::string* out = nullptr;
  size_t writeLimit = 0;
};

class FakeFs {
 public:
  bool exists(const char* path) const { return files.count(path) > 0; }
  bool remove(const char* path) { return files.erase(path) > 0; }
  bool openFileForWrite(const char*, const std::string& path, FakeFile& file) {
    file.out = &files[path];
    file.out->clear();
    file.writeLimit = writeLimit;
    return true;
  }
  bool rename(const char* from, const char* to) {
    if (failRename || !exists(from)) return false;
    files[to] = files[from];
    files.erase(from);
    return true;
  }

  std::map<std::string, std::string> files;
  size_t writeLimit = SIZE_MAX;
  bool failRename = false;
};

const std::string TMP = "/c/.tmp_3.html";
const std::string HTML = "/c/html/3.html";
const std::vector<std::string> CHUNKS = {"<html>", "<p>one</p>", "<p>two</p>", "</html>"};

int stopAfterChunks = -1;
int chunksAsked = 0;
bool stopAfter() { return stopAfterChunks >= 0 && chunksAsked++ >= stopAfterChunks; }

struct FillRun {
  FakeFs fs;
  int streams = 0;
  int pauses = 0;
  bool streamResult = true;

  HtmlFill fill(bool (*stopNow)()) {
    return fillHtmlCache<FakeFile>(
        fs, TMP, HTML,
        [this](Print& out) {
          streams++;
          for (const auto& chunk : CHUNKS) {
            const auto* bytes = reinterpret_cast<const uint8_t*>(chunk.data());
            // As ZipFile::readFileToStream with allowEarlyStop: a short write ends the stream as a success.
            if (out.write(bytes, chunk.size()) != chunk.size()) return true;
          }
          return streamResult;
        },
        stopNow, [this](uint32_t) { pauses++; });
  }
};

std::string whole() {
  std::string text;
  for (const auto& chunk : CHUNKS) text += chunk;
  return text;
}

class HtmlCacheFillTest : public ::testing::Test {
 protected:
  void SetUp() override {
    stopAfterChunks = -1;
    chunksAsked = 0;
  }
};

}  // namespace

TEST_F(HtmlCacheFillTest, WholeChapterIsRenamedIntoPlace) {
  FillRun run;
  EXPECT_EQ(run.fill(&stopAfter), HtmlFill::Cached);
  EXPECT_EQ(run.fs.files.at(HTML), whole());
  EXPECT_FALSE(run.fs.exists(TMP.c_str()));
}

TEST_F(HtmlCacheFillTest, StopLeavesNoHtmlAndNoTemp) {
  stopAfterChunks = 2;
  FillRun run;
  EXPECT_EQ(run.fill(&stopAfter), HtmlFill::Stopped);
  EXPECT_TRUE(run.fs.files.empty());
  EXPECT_EQ(run.streams, 1);
  EXPECT_EQ(run.pauses, 0);
}

TEST_F(HtmlCacheFillTest, StopBeforeTheFirstChunkWritesNothing) {
  stopAfterChunks = 0;
  FillRun run;
  EXPECT_EQ(run.fill(&stopAfter), HtmlFill::Stopped);
  EXPECT_TRUE(run.fs.files.empty());
}

TEST_F(HtmlCacheFillTest, StaleTempFromAnEarlierRunIsReplaced) {
  FillRun run;
  run.fs.files[TMP] = "<html><p>half";
  EXPECT_EQ(run.fill(nullptr), HtmlFill::Cached);
  EXPECT_EQ(run.fs.files.at(HTML), whole());
  EXPECT_FALSE(run.fs.exists(TMP.c_str()));
}

TEST_F(HtmlCacheFillTest, FailedStreamIsRetriedThenLeavesNothing) {
  FillRun run;
  run.streamResult = false;
  EXPECT_EQ(run.fill(&stopAfter), HtmlFill::Failed);
  EXPECT_EQ(run.streams, 3);
  EXPECT_EQ(run.pauses, 2);
  EXPECT_TRUE(run.fs.files.empty());
}

TEST_F(HtmlCacheFillTest, ShortFileWriteIsAFailureNotAStop) {
  FillRun run;
  run.fs.writeLimit = 8;
  EXPECT_EQ(run.fill(&stopAfter), HtmlFill::Failed);
  EXPECT_EQ(run.streams, 3);
  EXPECT_TRUE(run.fs.files.empty());
}

TEST_F(HtmlCacheFillTest, FailedRenameKeepsTheWholeTemp) {
  FillRun run;
  run.fs.failRename = true;
  EXPECT_EQ(run.fill(&stopAfter), HtmlFill::InTemp);
  EXPECT_EQ(run.fs.files.at(TMP), whole());
  EXPECT_FALSE(run.fs.exists(HTML.c_str()));
}
