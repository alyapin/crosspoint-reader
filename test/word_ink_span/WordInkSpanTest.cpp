#include <GfxRenderer.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "lib/Epub/Epub/blocks/TextBlock.h"
#include "lib/Epub/Epub/blocks/WordInkSpan.h"

TEST(WordInkSpan, BoundedByNextWordAndPad) {
  const int16_t xpos[] = {0, 40, 95};
  const WordInkSpan span = wordInkSpan(xpos, 3, 1, 6);
  EXPECT_EQ(span.left, 34);
  EXPECT_EQ(span.right, 101);
}

TEST(WordInkSpan, RightmostWordStaysOpen) {
  const int16_t xpos[] = {0, 40, 95};
  const WordInkSpan span = wordInkSpan(xpos, 3, 2, 6);
  EXPECT_EQ(span.left, 89);
  EXPECT_EQ(span.right, WordInkSpan::OPEN_RIGHT);
}

TEST(WordInkSpan, SamePositionLooksFurtherRight) {
  const int16_t xpos[] = {10, 10, 10, 70};
  EXPECT_EQ(wordInkSpan(xpos, 4, 0, 0).right, 70);
  EXPECT_EQ(wordInkSpan(xpos, 4, 1, 0).right, 70);
  const int16_t tail[] = {10, 30, 30};
  EXPECT_EQ(wordInkSpan(tail, 3, 1, 0).right, WordInkSpan::OPEN_RIGHT);
}

// Lays out ascending lines the way ParsedText does (next x = x + width + gap, gap possibly negative) and
// checks that every word's ink, overhanging its advance box on either side, stays inside its span when pad
// covers overhang plus the most negative gap. Portrait bands cross x, so this is what a skipped word needs.
TEST(WordInkSpan, InkOfRandomLinesStaysInsideSpan) {
  std::mt19937 rng(1234);
  std::uniform_int_distribution<int> wordCount(1, 14), width(0, 120), gap(-6, 30), overhang(0, 8);
  constexpr int MAX_OVERHANG = 8, MAX_NEGATIVE_GAP = 6, PAD = MAX_OVERHANG + MAX_NEGATIVE_GAP;
  for (int line = 0; line < 2000; ++line) {
    const int n = wordCount(rng);
    std::vector<int16_t> xpos;
    std::vector<int> inkLeft, inkRight;
    int x = std::uniform_int_distribution<int>(0, 40)(rng);
    for (int i = 0; i < n; ++i) {
      const int w = width(rng);
      xpos.push_back(static_cast<int16_t>(x));
      inkLeft.push_back(x - overhang(rng));
      inkRight.push_back(x + w + overhang(rng));
      x += w + std::max(gap(rng), -w);
    }
    for (int i = 0; i < n; ++i) {
      const WordInkSpan span = wordInkSpan(xpos.data(), static_cast<uint16_t>(n), static_cast<uint16_t>(i), PAD);
      EXPECT_LE(span.left, inkLeft[i]) << "line " << line << " word " << i;
      EXPECT_GE(span.right, inkRight[i]) << "line " << line << " word " << i;
    }
  }
}

namespace {
using Style = EpdFontFamily::Style;

std::vector<std::string> drawnWords(const TextBlock& block, GfxRenderer& renderer) {
  renderer.drawnTexts.clear();
  block.render(renderer, 0, 0, 0);
  return renderer.drawnTexts;
}
}  // namespace

// Stub ascender is 12, so the pad is 24.
TEST(TextBlockBand, SkipsWordsWhoseSpanMissesTheBand) {
  const TextBlock block({"aa", "bbb", "cc", "dddd", "ee"}, {0, 30, 70, 100, 150}, std::vector<Style>(5, Style::REGULAR),
                        {}, {});
  GfxRenderer renderer;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb", "cc", "dddd", "ee"}));
  renderer.stripActive = true;
  renderer.bandLeft = 120;
  renderer.bandRight = 200;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"cc", "dddd", "ee"}));
  renderer.bandLeft = 0;
  renderer.bandRight = 45;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb"}));
  renderer.bandRight = 46;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb", "cc"}));
}

TEST(TextBlockBand, DecoratedWordsAlwaysDrawAndKeepTheirLine) {
  const auto underline = static_cast<Style>(Style::REGULAR | EpdFontFamily::UNDERLINE);
  const TextBlock block({"aa", "bbb", "cc", "ee", "dddd"}, {0, 30, 100, 200, 400},
                        {underline, underline, Style::REGULAR, Style::REGULAR, underline}, {}, {});
  GfxRenderer renderer;
  renderer.drawnLineCount = 0;
  drawnWords(block, renderer);
  const int linesWithoutBand = renderer.drawnLineCount;
  renderer.stripActive = true;
  renderer.bandLeft = 380;
  renderer.bandRight = 460;
  renderer.drawnLineCount = 0;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb", "ee", "dddd"}));
  EXPECT_EQ(linesWithoutBand, 2);
  EXPECT_EQ(renderer.drawnLineCount, linesWithoutBand);
}

TEST(TextBlockBand, DescendingPositionsDrawEverything) {
  const TextBlock block({"aa", "bbb", "cc"}, {300, 150, 0}, std::vector<Style>(3, Style::REGULAR), {}, {});
  GfxRenderer renderer;
  renderer.stripActive = true;
  renderer.bandLeft = 0;
  renderer.bandRight = 40;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb", "cc"}));
}
