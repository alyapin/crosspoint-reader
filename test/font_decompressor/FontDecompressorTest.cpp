#include <Arduino.h>
#include <FontAlloc.h>
#include <Utf8.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "FontDecompressor.h"

namespace fontalloc {
int liveBlocks = 0;
int failNext = 0;
}  // namespace fontalloc

void* fiFontMalloc(const size_t size) {
  if (fontalloc::failNext > 0) {
    fontalloc::failNext--;
    return nullptr;
  }
  void* block = std::malloc(size > 0 ? size : 1);
  if (block) fontalloc::liveBlocks++;
  return block;
}

void fiFontFree(void* ptr) {
  if (!ptr) return;
  fontalloc::liveBlocks--;
  std::free(ptr);
}

// The firmware link drops uzlib's checksum entry point; the host link needs these.
extern "C" uint32_t uzlib_adler32(const void*, unsigned int, uint32_t sum) { return sum; }
extern "C" uint32_t uzlib_crc32(const void*, unsigned int, uint32_t crc) { return crc; }

namespace {

constexpr uint32_t kFirstCodepoint = 0x4E00;

uint8_t pixel(const uint32_t glyph, const int x, const int y) {
  return static_cast<uint8_t>((glyph * 7 + x * 3 + y * 5) & 3);
}

// A compressed font in the built-in layout: byte-aligned glyph rows inside each
// group, every group stored as one uncompressed DEFLATE block.
class TestFont {
 public:
  TestFont(const uint32_t glyphCount, const uint16_t glyphsPerGroup, const bool frequencyGrouped)
      : glyphsPerGroup_(glyphsPerGroup) {
    glyphs.resize(glyphCount);
    for (uint32_t i = 0; i < glyphCount; i++) {
      EpdGlyph& glyph = glyphs[i];
      glyph = {};
      glyph.width = static_cast<uint8_t>(3 + i % 5);
      glyph.height = static_cast<uint8_t>(4 + i % 3);
      glyph.dataLength = static_cast<uint16_t>((glyph.width * glyph.height + 3) / 4);
    }
    const auto groupCount = static_cast<uint16_t>((glyphCount + glyphsPerGroup - 1) / glyphsPerGroup);
    if (frequencyGrouped) {
      glyphToGroup.resize(glyphCount);
      for (uint32_t i = 0; i < glyphCount; i++) glyphToGroup[i] = static_cast<uint16_t>(i % groupCount);
    }
    groups.resize(groupCount);
    for (uint16_t g = 0; g < groupCount; g++) {
      std::vector<uint8_t> aligned;
      uint16_t count = 0;
      for (uint32_t i = 0; i < glyphCount; i++) {
        if (groupOf(i) != g) continue;
        appendAligned(i, aligned);
        count++;
      }
      EpdFontGroup& group = groups[g];
      group = {};
      group.compressedOffset = static_cast<uint32_t>(compressed.size());
      group.uncompressedSize = static_cast<uint32_t>(aligned.size());
      group.glyphCount = count;
      group.firstGlyphIndex = frequencyGrouped ? 0 : static_cast<uint32_t>(g) * glyphsPerGroup;
      appendStoredBlock(aligned);
      group.compressedSize = static_cast<uint32_t>(compressed.size()) - group.compressedOffset;
    }
    interval = {kFirstCodepoint, kFirstCodepoint + glyphCount - 1, 0};
    data = {};
    data.bitmap = compressed.data();
    data.glyph = glyphs.data();
    data.intervals = &interval;
    data.intervalCount = 1;
    data.is2Bit = true;
    data.groups = groups.data();
    data.groupCount = groupCount;
    data.glyphToGroup = frequencyGrouped ? glyphToGroup.data() : nullptr;
  }

  uint16_t groupOf(const uint32_t glyph) const {
    return glyphToGroup.empty() ? static_cast<uint16_t>(glyph / glyphsPerGroup_) : glyphToGroup[glyph];
  }

  std::vector<uint8_t> packed(const uint32_t glyph) const {
    const EpdGlyph& g = glyphs[glyph];
    std::vector<uint8_t> out(g.dataLength, 0);
    int bit = 0;
    for (int y = 0; y < g.height; y++) {
      for (int x = 0; x < g.width; x++, bit++) {
        out[bit / 4] |= static_cast<uint8_t>(pixel(glyph, x, y) << ((3 - bit % 4) * 2));
      }
    }
    return out;
  }

  static std::string text(const uint32_t firstGlyph, const uint32_t count) {
    std::string out;
    for (uint32_t i = 0; i < count; i++) utf8AppendCodepoint(kFirstCodepoint + firstGlyph + i, out);
    return out;
  }

  EpdFontData data{};
  std::vector<EpdGlyph> glyphs;

 private:
  void appendAligned(const uint32_t glyph, std::vector<uint8_t>& out) const {
    const EpdGlyph& g = glyphs[glyph];
    const int stride = (g.width + 3) / 4;
    for (int y = 0; y < g.height; y++) {
      for (int b = 0; b < stride; b++) {
        uint8_t byte = 0;
        for (int k = 0; k < 4; k++) {
          const int x = b * 4 + k;
          if (x < g.width) byte |= static_cast<uint8_t>(pixel(glyph, x, y) << ((3 - k) * 2));
        }
        out.push_back(byte);
      }
    }
  }

  void appendStoredBlock(const std::vector<uint8_t>& bytes) {
    const auto len = static_cast<uint16_t>(bytes.size());
    compressed.push_back(0x01);  // BFINAL, stored
    compressed.push_back(static_cast<uint8_t>(len & 0xFF));
    compressed.push_back(static_cast<uint8_t>(len >> 8));
    compressed.push_back(static_cast<uint8_t>(~len & 0xFF));
    compressed.push_back(static_cast<uint8_t>((~len >> 8) & 0xFF));
    compressed.insert(compressed.end(), bytes.begin(), bytes.end());
  }

  uint16_t glyphsPerGroup_;
  std::vector<EpdFontGroup> groups;
  std::vector<uint16_t> glyphToGroup;
  std::vector<uint8_t> compressed;
  EpdUnicodeInterval interval{};
};

class FontDecompressorTest : public ::testing::Test {
 protected:
  void SetUp() override {
    fontalloc::liveBlocks = 0;
    fontalloc::failNext = 0;
    ESP.freeHeap = 200 * 1024;
  }

  // Every glyph in the range is served from a page slot with its exact bitmap.
  void expectResident(FontDecompressor& decompressor, const TestFont& font, const EpdFontData* data,
                      const uint32_t first, const uint32_t count) {
    decompressor.resetStats();
    for (uint32_t i = first; i < first + count; i++) {
      const uint8_t* bitmap = decompressor.getBitmap(data, &font.glyphs[i], i);
      ASSERT_NE(nullptr, bitmap) << "glyph " << i;
      const auto expected = font.packed(i);
      EXPECT_EQ(0, std::memcmp(bitmap, expected.data(), expected.size())) << "glyph " << i;
    }
    EXPECT_EQ(count, decompressor.getStats().cacheHits);
    EXPECT_EQ(0U, decompressor.getStats().cacheMisses);
  }

  static int prewarm(FontDecompressor& decompressor, const EpdFontData* data, const uint32_t first,
                     const uint32_t count) {
    decompressor.resetStats();
    return decompressor.prewarmCache(data, TestFont::text(first, count).c_str());
  }
};

TEST_F(FontDecompressorTest, NextScopeReusesResidentGlyphsWithoutInflating) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  EXPECT_EQ(20U, decompressor.getStats().prewarmDecoded);
  EXPECT_EQ(3U, decompressor.getStats().uniqueGroupsAccessed);
  decompressor.trimCache();

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  EXPECT_EQ(20U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(0U, decompressor.getStats().prewarmDecoded);
  EXPECT_EQ(0U, decompressor.getStats().uniqueGroupsAccessed);
  expectResident(decompressor, font, &font.data, 0, 20);
}

TEST_F(FontDecompressorTest, OnlyGroupsOfMissingGlyphsAreInflated) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 8));
  decompressor.trimCache();
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 4, 8));  // glyphs 4..11: 8..11 live in group 1
  EXPECT_EQ(4U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(4U, decompressor.getStats().prewarmDecoded);
  EXPECT_EQ(1U, decompressor.getStats().uniqueGroupsAccessed);
  // The union stays: the first page's glyphs are still there.
  expectResident(decompressor, font, &font.data, 0, 12);
}

TEST_F(FontDecompressorTest, FrequencyGroupedFontKeepsExactBitmapsAcrossRebuilds) {
  TestFont font(96, 12, true);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 10, 30));
  decompressor.trimCache();
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 25, 40));
  EXPECT_EQ(15U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(25U, decompressor.getStats().prewarmDecoded);
  expectResident(decompressor, font, &font.data, 10, 55);
}

TEST_F(FontDecompressorTest, UnionOverThePageCapKeepsOnlyTheNewPage) {
  TestFont font(1100, 16, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 300));
  decompressor.trimCache();
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 250, 300));  // union 550 > 512
  EXPECT_EQ(50U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(250U, decompressor.getStats().prewarmDecoded);
  expectResident(decompressor, font, &font.data, 250, 300);
  decompressor.trimCache();

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 250));
  EXPECT_EQ(0U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(250U, decompressor.getStats().prewarmDecoded);
}

TEST_F(FontDecompressorTest, UnionWithinThePageCapAccumulates) {
  TestFont font(1100, 16, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 250));
  decompressor.trimCache();
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 250, 250));
  decompressor.trimCache();
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 250));
  EXPECT_EQ(250U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(0U, decompressor.getStats().prewarmDecoded);
  expectResident(decompressor, font, &font.data, 0, 500);
}

TEST_F(FontDecompressorTest, TightHeapReleasesSlotsAtTheScopeBoundary) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  ESP.freeHeap = 8 * 1024;
  decompressor.trimCache();
  EXPECT_EQ(0, fontalloc::liveBlocks);
  ESP.freeHeap = 200 * 1024;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  EXPECT_EQ(0U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(20U, decompressor.getStats().prewarmDecoded);
}

TEST_F(FontDecompressorTest, TightHeapServesHitsButRebuildsMissesFromScratch) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  ESP.freeHeap = 8 * 1024;
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  EXPECT_EQ(20U, decompressor.getStats().prewarmReused);

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 10, 20));
  EXPECT_EQ(0U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(20U, decompressor.getStats().prewarmDecoded);
  expectResident(decompressor, font, &font.data, 10, 20);
  decompressor.resetStats();
  ASSERT_NE(nullptr, decompressor.getBitmap(&font.data, &font.glyphs[0], 0));
  EXPECT_EQ(1U, decompressor.getStats().cacheMisses);  // glyph 0 was dropped with the old buffer
}

TEST_F(FontDecompressorTest, ClearCacheFreesEverything) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  // A glyph outside the slot goes through the hot group.
  ASSERT_NE(nullptr, decompressor.getBitmap(&font.data, &font.glyphs[40], 40));
  decompressor.clearCache();
  EXPECT_EQ(0, fontalloc::liveBlocks);

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 20));
  EXPECT_EQ(20U, decompressor.getStats().prewarmDecoded);
}

TEST_F(FontDecompressorTest, FullSlotsEvictTheLeastRecentlyUsedFont) {
  TestFont font(64, 8, false);
  EpdFontData fonts[FontDecompressor::MAX_PAGE_SLOTS + 1];
  for (auto& data : fonts) data = font.data;
  FontDecompressor decompressor;

  for (uint8_t i = 0; i < FontDecompressor::MAX_PAGE_SLOTS; i++) ASSERT_EQ(0, prewarm(decompressor, &fonts[i], 0, 4));
  decompressor.trimCache();
  for (uint8_t i = 1; i < FontDecompressor::MAX_PAGE_SLOTS; i++) ASSERT_EQ(0, prewarm(decompressor, &fonts[i], 0, 4));
  decompressor.trimCache();

  ASSERT_EQ(0, prewarm(decompressor, &fonts[FontDecompressor::MAX_PAGE_SLOTS], 0, 4));
  expectResident(decompressor, font, &fonts[FontDecompressor::MAX_PAGE_SLOTS], 0, 4);
  ASSERT_EQ(0, prewarm(decompressor, &fonts[1], 0, 4));
  EXPECT_EQ(4U, decompressor.getStats().prewarmReused);
  ASSERT_EQ(0, prewarm(decompressor, &fonts[0], 0, 4));
  EXPECT_EQ(4U, decompressor.getStats().prewarmDecoded);
}

TEST_F(FontDecompressorTest, SlotsUsedInTheCurrentScopeAreNeverEvicted) {
  TestFont font(64, 8, false);
  EpdFontData fonts[FontDecompressor::MAX_PAGE_SLOTS + 1];
  for (auto& data : fonts) data = font.data;
  FontDecompressor decompressor;

  for (uint8_t i = 0; i < FontDecompressor::MAX_PAGE_SLOTS; i++) ASSERT_EQ(0, prewarm(decompressor, &fonts[i], 0, 4));
  EXPECT_EQ(-1, prewarm(decompressor, &fonts[FontDecompressor::MAX_PAGE_SLOTS], 0, 4));
  for (uint8_t i = 0; i < FontDecompressor::MAX_PAGE_SLOTS; i++) expectResident(decompressor, font, &fonts[i], 0, 4);
}

TEST_F(FontDecompressorTest, AllocationFailureRebuildsFromScratch) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 8));
  decompressor.trimCache();
  fontalloc::failNext = 1;
  ASSERT_EQ(0, prewarm(decompressor, &font.data, 4, 8));
  EXPECT_EQ(0U, decompressor.getStats().prewarmReused);
  EXPECT_EQ(8U, decompressor.getStats().prewarmDecoded);
  expectResident(decompressor, font, &font.data, 4, 8);
}

TEST_F(FontDecompressorTest, SecondAllocationFailureLeavesGlyphsToTheHotGroup) {
  TestFont font(64, 8, false);
  FontDecompressor decompressor;

  ASSERT_EQ(0, prewarm(decompressor, &font.data, 0, 8));
  decompressor.trimCache();
  fontalloc::failNext = 2;
  EXPECT_GT(prewarm(decompressor, &font.data, 4, 8), 0);
  for (uint32_t i = 4; i < 12; i++) {
    const uint8_t* bitmap = decompressor.getBitmap(&font.data, &font.glyphs[i], i);
    ASSERT_NE(nullptr, bitmap);
    const auto expected = font.packed(i);
    EXPECT_EQ(0, std::memcmp(bitmap, expected.data(), expected.size())) << "glyph " << i;
  }
  decompressor.clearCache();
  EXPECT_EQ(0, fontalloc::liveBlocks);
}

}  // namespace
