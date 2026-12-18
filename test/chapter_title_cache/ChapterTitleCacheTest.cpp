#include <gtest/gtest.h>

#include <functional>
#include <optional>
#include <string>

#include "activities/reader/ChapterTitleCache.h"

namespace {
struct Toc {
  int lookups = 0;
  std::optional<std::string> operator()(const int spine) {
    lookups++;
    if (spine == 3) return std::nullopt;
    return "Chapter " + std::to_string(spine);
  }
};
}  // namespace

// Every page draws the status bar twice; the book is read once per chapter.
TEST(ChapterTitleCache, LooksUpOncePerChapter) {
  ChapterTitleCache cache;
  Toc toc;
  for (int draw = 0; draw < 6; draw++) {
    const std::string* title = cache.get(1, std::ref(toc));
    ASSERT_NE(title, nullptr);
    EXPECT_EQ(*title, "Chapter 1");
  }
  EXPECT_EQ(toc.lookups, 1);
}

TEST(ChapterTitleCache, NewChapterIsLookedUp) {
  ChapterTitleCache cache;
  Toc toc;
  cache.get(1, std::ref(toc));
  const std::string* title = cache.get(2, std::ref(toc));
  ASSERT_NE(title, nullptr);
  EXPECT_EQ(*title, "Chapter 2");
  title = cache.get(1, std::ref(toc));
  ASSERT_NE(title, nullptr);
  EXPECT_EQ(*title, "Chapter 1");
  EXPECT_EQ(toc.lookups, 3);
}

TEST(ChapterTitleCache, ChapterWithoutContentsEntryIsRemembered) {
  ChapterTitleCache cache;
  Toc toc;
  EXPECT_EQ(cache.get(3, std::ref(toc)), nullptr);
  EXPECT_EQ(cache.get(3, std::ref(toc)), nullptr);
  EXPECT_EQ(toc.lookups, 1);
}

TEST(ChapterTitleCache, FirstSpineIsLookedUp) {
  ChapterTitleCache cache;
  Toc toc;
  const std::string* title = cache.get(0, std::ref(toc));
  ASSERT_NE(title, nullptr);
  EXPECT_EQ(*title, "Chapter 0");
  EXPECT_EQ(toc.lookups, 1);
}
