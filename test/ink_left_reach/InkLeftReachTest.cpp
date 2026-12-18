#include <GfxRenderer.h>
#include <builtinFonts/notosans_14_bold.h>
#include <builtinFonts/notosans_14_bolditalic.h>
#include <builtinFonts/notosans_14_italic.h>
#include <builtinFonts/notosans_14_regular.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "lib/EpdFont/EpdFont.h"
#include "lib/Epub/Epub/blocks/TextBlock.h"

namespace {

// clang-format off
// 'f' is a swash reaching 30 px left of its pen; U+0301 is a zero-advance mark.
const EpdGlyph kGlyphs[] = {
  //            width height advanceX left top
  /* '.'    */ {  2,  2,  48,   1,  2, 0, 0 },
  /* 'T'    */ { 10, 12, 176,   0, 12, 0, 0 },
  /* 'a'    */ {  8,  8, 160,   0,  8, 0, 0 },
  /* 'f'    */ { 40, 20,  96, -30, 16, 0, 0 },
  /* U+0301 */ {  6,  3,   0,  -5, 14, 0, 0 },
};
const EpdUnicodeInterval kIntervals[] = {
  { 0x2E, 0x2E, 0 }, { 0x54, 0x54, 1 }, { 0x61, 0x61, 2 }, { 0x66, 0x66, 3 }, { 0x301, 0x301, 4 },
};
const uint16_t kKernLeftCodepoints[] = { 0x2E };
const uint8_t kKernLeftClassIds[] = { 1 };
const uint16_t kKernRightCodepoints[] = { 0x54 };
const uint8_t kKernRightClassIds[] = { 1 };
const uint16_t kKernRowOffsets[] = { 0, 1 };
const uint8_t kKernSparseCols[] = { 0 };
// clang-format on

EpdFontData swashFont(const int8_t* kernValues) {
  EpdFontData data{};
  data.glyph = kGlyphs;
  data.intervals = kIntervals;
  data.intervalCount = 5;
  data.advanceY = 20;
  data.ascender = 16;
  data.kernLeftCodepoints = kKernLeftCodepoints;
  data.kernLeftClassIds = kKernLeftClassIds;
  data.kernRightCodepoints = kKernRightCodepoints;
  data.kernRightClassIds = kKernRightClassIds;
  data.kernRowOffsets = kKernRowOffsets;
  data.kernSparseCols = kKernSparseCols;
  data.kernSparseValues = kernValues;
  data.kernLeftEntryCount = 1;
  data.kernRightEntryCount = 1;
  data.kernLeftClassCount = 1;
  data.kernRightClassCount = 1;
  return data;
}

// "." then "T" kerned by -1.5 px: the halved SUP advance of "." (1.5 px) still keeps the pen in place.
const int8_t kKernHoldsPen[] = {-24};
// -2.5 px: a SUP "." followed by "T" moves the pen left.
const int8_t kKernPullsPenBack[] = {-40};

const EpdGlyph* noGlyph(void*, uint32_t) { return nullptr; }
int8_t noKern(void*, uint32_t, uint32_t) { return 0; }

using Style = EpdFontFamily::Style;

std::vector<std::string> drawnWords(const TextBlock& block, GfxRenderer& renderer) {
  renderer.drawnTexts.clear();
  block.render(renderer, 0, 0, 0);
  return renderer.drawnTexts;
}

}  // namespace

// Widest glyph (a combining mark can be centered over a base that wide) minus the most negative left bearing.
TEST(InkLeftReach, OverhangingSwashSetsTheReach) {
  const EpdFontData data = swashFont(kKernHoldsPen);
  EXPECT_EQ(EpdFont(&data).inkLeftReach(), 40 + 30);
}

TEST(InkLeftReach, KerningThatPullsThePenBackIsUnproven) {
  const EpdFontData data = swashFont(kKernPullsPenBack);
  EXPECT_EQ(EpdFont(&data).inkLeftReach(), -1);
}

TEST(InkLeftReach, HandlerFacesAreUnproven) {
  EpdFontData sd = swashFont(kKernHoldsPen);
  sd.glyphMissHandler = noGlyph;
  EXPECT_EQ(EpdFont(&sd).inkLeftReach(), -1);
  EpdFontData ttf = swashFont(kKernHoldsPen);
  ttf.kernHandler = noKern;
  EXPECT_EQ(EpdFont(&ttf).inkLeftReach(), -1);
  EpdFontData empty = swashFont(kKernHoldsPen);
  empty.intervalCount = 0;
  EXPECT_EQ(EpdFont(&empty).inkLeftReach(), -1);
}

TEST(InkLeftReach, DefaultReaderFacesAreProven) {
  for (const EpdFontData* data :
       {&notosans_14_regular, &notosans_14_bold, &notosans_14_italic, &notosans_14_bolditalic}) {
    EXPECT_GT(EpdFont(data).inkLeftReach(), 0);
  }
}

// A word whose swash can reach back into the band draws; one past the reach is skipped.
TEST(TextBlockBand, SkipsOnlyWordsStartingPastTheBandPlusReach) {
  const EpdFontData data = swashFont(kKernHoldsPen);
  const int reach = EpdFont(&data).inkLeftReach();
  const TextBlock block({"aa", "fa", "af", "aaa"},
                        {0, 30, static_cast<int16_t>(50 + reach), static_cast<int16_t>(51 + reach)},
                        std::vector<Style>(4, Style::REGULAR), {}, {});
  GfxRenderer renderer;
  renderer.inkLeftReach = reach;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "fa", "af", "aaa"}));
  renderer.stripActive = true;
  renderer.bandLeft = 0;
  renderer.bandRight = 50;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "fa", "af"}));
  // Words left of the band have no proven right bound, so they always draw.
  renderer.bandLeft = 200;
  renderer.bandRight = 300;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "fa", "af", "aaa"}));
}

TEST(TextBlockBand, UnprovenReachDrawsEverything) {
  const TextBlock block({"aa", "bbb", "cc"}, {0, 150, 300}, std::vector<Style>(3, Style::REGULAR), {}, {});
  GfxRenderer renderer;
  renderer.stripActive = true;
  renderer.bandLeft = 0;
  renderer.bandRight = 40;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb", "cc"}));
}

TEST(TextBlockBand, DecoratedWordsAlwaysDrawAndKeepTheirLine) {
  const auto underline = static_cast<Style>(Style::REGULAR | EpdFontFamily::UNDERLINE);
  const TextBlock block({"aa", "bbb", "cc", "ee", "dddd"}, {0, 30, 100, 200, 400},
                        {underline, underline, Style::REGULAR, Style::REGULAR, underline}, {}, {});
  GfxRenderer renderer;
  renderer.inkLeftReach = 0;
  renderer.drawnLineCount = 0;
  drawnWords(block, renderer);
  const int linesWithoutBand = renderer.drawnLineCount;
  renderer.stripActive = true;
  renderer.bandLeft = 0;
  renderer.bandRight = 60;
  renderer.drawnLineCount = 0;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"aa", "bbb", "dddd"}));
  EXPECT_EQ(linesWithoutBand, 2);
  EXPECT_EQ(renderer.drawnLineCount, linesWithoutBand);
}

TEST(TextBlockBand, DescendingPositionsSkipPerWord) {
  const TextBlock block({"aa", "bbb", "cc"}, {300, 150, 0}, std::vector<Style>(3, Style::REGULAR), {}, {});
  GfxRenderer renderer;
  renderer.inkLeftReach = 0;
  renderer.stripActive = true;
  renderer.bandLeft = 0;
  renderer.bandRight = 40;
  EXPECT_EQ(drawnWords(block, renderer), (std::vector<std::string>{"cc"}));
}
