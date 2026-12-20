#include <ChunkedRead.h>
#include <EpdFont.h>
#include <EpdFontFamily.h>
#include <TtfEpdFont.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

const std::vector<uint8_t>& fixture() {
  static const std::vector<uint8_t> bytes = [] {
    std::ifstream in(FONT_FIXTURE, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
  }();
  return bytes;
}

void addRegular(TtfEpdFont& font) {
  font.addResidentSource(TtfEpdFont::Regular, fixture().data(), static_cast<uint32_t>(fixture().size()));
}

// Counts its calls and serves the fixture as a resident source, unless it fails.
struct Loader {
  int calls = 0;
  bool fail = false;
  static bool load(void* ctx, TtfEpdFont& font, const uint8_t style) {
    auto* self = static_cast<Loader*>(ctx);
    self->calls++;
    if (self->fail) return false;
    font.addResidentSource(style, fixture().data(), static_cast<uint32_t>(fixture().size()));
    return true;
  }
};

// Serves the fixture from memory; `limit` cuts it short.
struct FakeFile {
  size_t pos = 0;
  size_t limit = SIZE_MAX;
  int reads = 0;
  int read(void* out, const size_t n) {
    reads++;
    const size_t end = std::min({pos + n, fixture().size(), limit});
    const size_t got = end > pos ? end - pos : 0;
    std::memcpy(out, fixture().data() + pos, got);
    pos += got;
    return static_cast<int>(got);
  }
};

const EpdGlyph* glyph(const TtfEpdFont& font, const EpdFontFamily::Style style, const uint32_t cp) {
  return EpdFont(font.family().getData(style)).getGlyph(cp);
}

}  // namespace

TEST(TtfEpdFontDeferred, StyleIsReadOnItsFirstGlyph) {
  ASSERT_FALSE(fixture().empty());
  Loader italic;
  TtfEpdFont font;
  addRegular(font);
  font.addDeferredSource(TtfEpdFont::Italic, &Loader::load, &italic);
  ASSERT_TRUE(font.load(14));
  ASSERT_TRUE(font.build("Ab"));
  ASSERT_NE(glyph(font, EpdFontFamily::BOLD, 'A'), nullptr);
  EXPECT_EQ(italic.calls, 0);

  ASSERT_NE(glyph(font, EpdFontFamily::ITALIC, 'A'), nullptr);
  EXPECT_EQ(italic.calls, 1);
  // Bold-italic builds on the italic file, and a resize keeps it: read once.
  ASSERT_NE(glyph(font, EpdFontFamily::BOLD_ITALIC, 'A'), nullptr);
  ASSERT_TRUE(font.load(16));
  ASSERT_NE(glyph(font, EpdFontFamily::ITALIC, 'A'), nullptr);
  EXPECT_EQ(italic.calls, 1);
}

// A style that cannot be read renders as if its file had never been supplied.
TEST(TtfEpdFontDeferred, UnreadableStyleIsDerived) {
  Loader italic;
  italic.fail = true;
  TtfEpdFont font;
  addRegular(font);
  font.addDeferredSource(TtfEpdFont::Italic, &Loader::load, &italic);
  TtfEpdFont plain;
  addRegular(plain);
  ASSERT_TRUE(font.load(14));
  ASSERT_TRUE(plain.load(14));

  for (const auto style : {EpdFontFamily::BOLD_ITALIC, EpdFontFamily::ITALIC}) {
    const EpdGlyph* got = glyph(font, style, 'A');
    const EpdGlyph* want = glyph(plain, style, 'A');
    ASSERT_NE(got, nullptr);
    ASSERT_NE(want, nullptr);
    EXPECT_EQ(got->width, want->width);
    EXPECT_EQ(got->left, want->left);
    EXPECT_EQ(got->advanceX, want->advanceX);
  }
  EXPECT_EQ(italic.calls, 1);
}

TEST(ChunkedRead, ReadsEverything) {
  FakeFile file;
  std::vector<uint8_t> bytes;
  EXPECT_EQ(readChunked(file, fixture().size(), 4096, bytes, [] { return false; }), ChunkedRead::Done);
  EXPECT_EQ(bytes, fixture());
}

TEST(ChunkedRead, ShortReadReleasesTheBuffer) {
  FakeFile file;
  file.limit = 10000;
  std::vector<uint8_t> bytes;
  EXPECT_EQ(readChunked(file, fixture().size(), 4096, bytes, [] { return false; }), ChunkedRead::Failed);
  EXPECT_EQ(bytes.capacity(), 0u);
}

// Input between chunks drops the preload; the style still loads on its first glyph.
TEST(ChunkedRead, StoppedPreloadLeavesTheStyleToItsFirstGlyph) {
  FakeFile file;
  std::vector<uint8_t> bytes;
  int asked = 0;
  EXPECT_EQ(readChunked(file, fixture().size(), 4096, bytes, [&] { return ++asked == 3; }), ChunkedRead::Stopped);
  EXPECT_EQ(file.reads, 2);
  EXPECT_EQ(bytes.capacity(), 0u);

  Loader italic;
  TtfEpdFont font;
  addRegular(font);
  font.addDeferredSource(TtfEpdFont::Italic, &Loader::load, &italic);
  ASSERT_TRUE(font.load(14));
  ASSERT_NE(glyph(font, EpdFontFamily::ITALIC, 'A'), nullptr);
  EXPECT_EQ(italic.calls, 1);
}
