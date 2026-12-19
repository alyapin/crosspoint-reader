#include <gtest/gtest.h>

#include <functional>
#include <optional>
#include <vector>

#include "activities/reader/DeferredProgress.h"

namespace {
struct Writer {
  std::vector<ProgressRecord> written;
  bool ok = true;
  bool operator()(const ProgressRecord& record) {
    written.push_back(record);
    return ok;
  }
};

// progress.bin as ProgressFile::writeAtomic leaves it: a failed rename comes after the old file is removed.
struct Card {
  std::optional<ProgressRecord> file;
  bool renameFails = false;
  bool operator()(const ProgressRecord& record) {
    if (renameFails) {
      file.reset();
      return false;
    }
    file = record;
    return true;
  }
};

ProgressRecord at(const int spine, const int page, const int count = 10) { return {spine, page, count, 100u * page}; }
}  // namespace

TEST(DeferredProgress, NothingDrawnWritesNothing) {
  DeferredProgress progress;
  Writer writer;
  progress.flush(std::ref(writer));
  EXPECT_TRUE(writer.written.empty());
}

TEST(DeferredProgress, WritesThePageOnceAfterItIsDrawn) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  progress.flush(std::ref(writer));
  ASSERT_EQ(writer.written.size(), 1u);
  EXPECT_EQ(writer.written[0].spine, 2);
  EXPECT_EQ(writer.written[0].page, 5);
  EXPECT_EQ(writer.written[0].pageCount, 10);
  EXPECT_EQ(writer.written[0].visibleOffset, 500u);
}

// Pages turned faster than the reader idles are written as the last one only.
TEST(DeferredProgress, LaterPagesReplaceAnUnwrittenOne) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 5), 10);
  progress.noteShown(at(2, 6), 10);
  progress.noteShown(at(3, 0), 10);
  progress.flush(std::ref(writer));
  ASSERT_EQ(writer.written.size(), 1u);
  EXPECT_EQ(writer.written[0].spine, 3);
  EXPECT_EQ(writer.written[0].page, 0);
}

TEST(DeferredProgress, RedrawOfTheWrittenPageIsNotWrittenAgain) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  EXPECT_EQ(writer.written.size(), 1u);
}

// While a chapter builds, the count written is an estimate that differs from the laid-out count.
TEST(DeferredProgress, BuildingChapterIsWrittenOnEveryDraw) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 0, 40), 2);
  progress.flush(std::ref(writer));
  progress.noteShown(at(2, 0, 38), 9);
  progress.flush(std::ref(writer));
  ASSERT_EQ(writer.written.size(), 2u);
  EXPECT_EQ(writer.written[1].pageCount, 38);
}

TEST(DeferredProgress, FailedWriteIsRetriedByTheNextFlush) {
  DeferredProgress progress;
  Writer writer;
  writer.ok = false;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  // Exit or sleep flushes again with no new page drawn.
  writer.ok = true;
  progress.flush(std::ref(writer));
  progress.flush(std::ref(writer));
  ASSERT_EQ(writer.written.size(), 2u);
  EXPECT_EQ(writer.written[1].spine, 2);
  EXPECT_EQ(writer.written[1].page, 5);
}

TEST(DeferredProgress, PageDrawnAfterAFailedWriteReplacesIt) {
  DeferredProgress progress;
  Writer writer;
  writer.ok = false;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  writer.ok = true;
  progress.noteShown(at(2, 6), 10);
  progress.flush(std::ref(writer));
  ASSERT_EQ(writer.written.size(), 2u);
  EXPECT_EQ(writer.written[1].page, 6);
}

TEST(DeferredProgress, DirectWriteDropsTheOlderPendingPosition) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 5), 10);
  progress.supersede();
  progress.flush(std::ref(writer));
  EXPECT_TRUE(writer.written.empty());
}

TEST(DeferredProgress, BackToTheWrittenPageDropsTheNewerOne) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  progress.noteShown(at(2, 6), 10);
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  EXPECT_EQ(writer.written.size(), 1u);
}

TEST(DeferredProgress, BackToTheWrittenPageAfterAFailedRenameRestoresIt) {
  DeferredProgress progress;
  Card card;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(card));
  card.renameFails = true;
  progress.noteShown(at(2, 6), 10);
  progress.flush(std::ref(card));
  card.renameFails = false;
  progress.noteShown(at(2, 5), 10);
  // Exit or sleep.
  progress.flush(std::ref(card));
  ASSERT_TRUE(card.file.has_value());
  EXPECT_EQ(card.file->page, 5);
}

TEST(DeferredProgress, FailedDirectWriteRewritesTheWrittenPage) {
  DeferredProgress progress;
  Writer writer;
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  progress.forgetSaved();
  progress.noteShown(at(2, 5), 10);
  progress.flush(std::ref(writer));
  ASSERT_EQ(writer.written.size(), 2u);
  EXPECT_EQ(writer.written[1].page, 5);
}
