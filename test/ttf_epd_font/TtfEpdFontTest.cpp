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

// The buffer is the source's reservation: emptied, never released, so a retry allocates nothing.
TEST(ChunkedRead, ShortReadKeepsTheReservation) {
  FakeFile file;
  file.limit = 10000;
  std::vector<uint8_t> bytes;
  EXPECT_EQ(readChunked(file, fixture().size(), 4096, bytes, [] { return false; }), ChunkedRead::Failed);
  EXPECT_TRUE(bytes.empty());
  EXPECT_GE(bytes.capacity(), fixture().size());
}

// Input between chunks drops the preload; the style still loads on its first glyph.
TEST(ChunkedRead, StoppedPreloadLeavesTheStyleToItsFirstGlyph) {
  FakeFile file;
  std::vector<uint8_t> bytes;
  int asked = 0;
  EXPECT_EQ(readChunked(file, fixture().size(), 4096, bytes, [&] { return ++asked == 3; }), ChunkedRead::Stopped);
  EXPECT_EQ(file.reads, 2);
  EXPECT_TRUE(bytes.empty());

  Loader italic;
  TtfEpdFont font;
  addRegular(font);
  font.addDeferredSource(TtfEpdFont::Italic, &Loader::load, &italic);
  ASSERT_TRUE(font.load(14));
  ASSERT_NE(glyph(font, EpdFontFamily::ITALIC, 'A'), nullptr);
  EXPECT_EQ(italic.calls, 1);
}

// One source shared by several fonts (reader face, UI fallbacks, variants), as in SdCardFontSystem:
// the first font to need the style reads it, the others reuse the bytes or the failure.
struct SharedSource {
  enum State { Pending, Loaded, Dropped } state = Pending;
  bool readFails = false;
  int reads = 0;
  static bool load(void* ctx, TtfEpdFont& font, const uint8_t style) {
    auto* self = static_cast<SharedSource*>(ctx);
    if (self->state == Pending) {
      self->reads++;
      self->state = self->readFails ? Dropped : Loaded;
    }
    if (self->state == Dropped) return false;
    font.addResidentSource(style, fixture().data(), static_cast<uint32_t>(fixture().size()));
    return true;
  }
};

TEST(TtfEpdFontDeferred, FontsSharingASourceReadItOnce) {
  for (const bool readFails : {false, true}) {
    SharedSource italic;
    italic.readFails = readFails;
    TtfEpdFont reader;
    TtfEpdFont ui;
    TtfEpdFont plain;
    for (TtfEpdFont* font : {&reader, &ui}) {
      addRegular(*font);
      font->addDeferredSource(TtfEpdFont::Italic, &SharedSource::load, &italic);
      ASSERT_TRUE(font->load(14));
    }
    addRegular(plain);
    ASSERT_TRUE(plain.load(14));
    ASSERT_NE(glyph(reader, EpdFontFamily::ITALIC, 'A'), nullptr);
    const EpdGlyph* got = glyph(ui, EpdFontFamily::ITALIC, 'A');
    ASSERT_NE(got, nullptr);
    EXPECT_EQ(italic.reads, 1);
    // A dropped style derives in every font that shares it.
    if (readFails) EXPECT_EQ(got->advanceX, glyph(plain, EpdFontFamily::ITALIC, 'A')->advanceX);
  }
}

// A loader that reports success without configuring the style still leaves it derived, not blank.
TEST(TtfEpdFontDeferred, LoaderThatFillsNothingIsDerived) {
  TtfEpdFont font;
  addRegular(font);
  font.addDeferredSource(
      TtfEpdFont::Italic, [](void*, TtfEpdFont&, uint8_t) { return true; }, nullptr);
  ASSERT_TRUE(font.load(14));
  EXPECT_NE(glyph(font, EpdFontFamily::ITALIC, 'A'), nullptr);
}
