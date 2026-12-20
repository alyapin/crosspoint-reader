#include <HalStorage.h>
#include <ZipFile.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "Epub/Epub/HtmlCacheFill.h"

namespace {

constexpr uint16_t METHOD_STORED = 0;
constexpr uint16_t METHOD_DEFLATED = 8;

// "Hello from the deflated entry. " repeated four times, raw deflate (no zlib header).
const std::string DEFLATED_TEXT = [] {
  std::string text;
  for (int i = 0; i < 4; i++) text += "Hello from the deflated entry. ";
  return text;
}();
const std::vector<uint8_t> DEFLATED_BYTES = {0xf3, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0x48, 0x2b, 0xca, 0xcf, 0x55, 0x28,
                                             0xc9, 0x48, 0x55, 0x48, 0x49, 0x4d, 0xcb, 0x49, 0x2c, 0x49, 0x4d, 0x51,
                                             0x48, 0xcd, 0x2b, 0x29, 0xaa, 0xd4, 0x53, 0xf0, 0xa0, 0xa5, 0x34, 0x00};

void putLe16(std::vector<uint8_t>& out, uint16_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

void putLe32(std::vector<uint8_t>& out, uint32_t value) {
  putLe16(out, static_cast<uint16_t>(value));
  putLe16(out, static_cast<uint16_t>(value >> 16));
}

void putBytes(std::vector<uint8_t>& out, const std::string& bytes) {
  out.insert(out.end(), bytes.begin(), bytes.end());
}

// Central directory offset from the end record, which the test EPUBs end with (no archive comment).
uint32_t centralDirectoryOffsetOf(const std::vector<uint8_t>& bytes) {
  const uint8_t* end = bytes.data() + bytes.size() - 22;
  return end[16] | end[17] << 8 | end[18] << 16 | static_cast<uint32_t>(end[19]) << 24;
}

// Minimal zip writer: local headers, central directory, end of central directory.
class ZipBuilder {
 public:
  ZipBuilder& addStored(const std::string& name, const std::string& content, const std::string& extra = "",
                        const std::string& comment = "") {
    entries.push_back({name, std::vector<uint8_t>(content.begin(), content.end()),
                       static_cast<uint32_t>(content.size()), METHOD_STORED, extra, comment, 0, 0});
    return *this;
  }

  // dataDescriptor: flag bit 3, sizes zero in the local header and written after the data.
  ZipBuilder& addDeflated(const std::string& name, const std::vector<uint8_t>& raw, uint32_t uncompressedSize,
                          bool dataDescriptor = false) {
    entries.push_back(
        {name, raw, uncompressedSize, METHOD_DEFLATED, "", "", dataDescriptor ? uint16_t{8} : uint16_t{0}, 0});
    return *this;
  }

  std::vector<uint8_t> build() {
    std::vector<uint8_t> out;
    for (auto& entry : entries) {
      entry.localOffset = static_cast<uint32_t>(out.size());
      putLe32(out, 0x04034b50);
      putLe16(out, 20);  // version needed
      putLe16(out, entry.flags);
      putLe16(out, entry.method);
      putLe32(out, 0);  // time + date
      putLe32(out, 0);  // crc, not checked by the reader
      const bool descriptor = entry.flags & 8;
      putLe32(out, descriptor ? 0 : static_cast<uint32_t>(entry.data.size()));
      putLe32(out, descriptor ? 0 : entry.uncompressedSize);
      putLe16(out, static_cast<uint16_t>(entry.name.size()));
      putLe16(out, static_cast<uint16_t>(entry.extra.size()));
      putBytes(out, entry.name);
      putBytes(out, entry.extra);
      out.insert(out.end(), entry.data.begin(), entry.data.end());
      if (descriptor) {
        putLe32(out, 0x08074b50);
        putLe32(out, 0);  // crc
        putLe32(out, static_cast<uint32_t>(entry.data.size()));
        putLe32(out, entry.uncompressedSize);
      }
    }
    centralDirOffset = static_cast<uint32_t>(out.size());
    for (const auto& entry : entries) {
      putLe32(out, 0x02014b50);
      putLe16(out, 20);  // version made by
      putLe16(out, 20);  // version needed
      putLe16(out, entry.flags);
      putLe16(out, entry.method);
      putLe32(out, 0);  // time + date
      putLe32(out, 0);  // crc
      putLe32(out, static_cast<uint32_t>(entry.data.size()));
      putLe32(out, entry.uncompressedSize);
      putLe16(out, static_cast<uint16_t>(entry.name.size()));
      putLe16(out, static_cast<uint16_t>(entry.extra.size()));
      putLe16(out, static_cast<uint16_t>(entry.comment.size()));
      putLe16(out, 0);  // disk number start
      putLe16(out, 0);  // internal attributes
      putLe32(out, 0);  // external attributes
      putLe32(out, entry.localOffset);
      putBytes(out, entry.name);
      putBytes(out, entry.extra);
      putBytes(out, entry.comment);
    }
    const uint32_t centralDirSize = static_cast<uint32_t>(out.size()) - centralDirOffset;
    putLe32(out, 0x06054b50);
    putLe16(out, 0);  // this disk
    putLe16(out, 0);  // central directory disk
    putLe16(out, static_cast<uint16_t>(entries.size()));
    putLe16(out, static_cast<uint16_t>(entries.size()));
    putLe32(out, centralDirSize);
    putLe32(out, centralDirOffset);
    putLe16(out, 0);  // comment length
    return out;
  }

  uint32_t centralDirOffset = 0;

 private:
  struct Entry {
    std::string name;
    std::vector<uint8_t> data;
    uint32_t uncompressedSize;
    uint16_t method;
    std::string extra;
    std::string comment;
    uint16_t flags;
    uint32_t localOffset;
  };
  std::vector<Entry> entries;
};

class VectorSink : public Print {
 public:
  size_t write(uint8_t byte) override {
    bytes.push_back(byte);
    return 1;
  }
  size_t write(const uint8_t* data, size_t size) override {
    bytes.insert(bytes.end(), data, data + size);
    return size;
  }
  std::string text() const { return std::string(bytes.begin(), bytes.end()); }

 private:
  std::vector<uint8_t> bytes;
};

class ZipFileTest : public ::testing::Test {
 protected:
  // ZipFile keeps a reference to its path, so the fixture owns the string.
  const std::string path = "/books/sample.epub";

  void install(ZipBuilder& builder) {
    std::vector<uint8_t> bytes = builder.build();
    centralDirOffset = builder.centralDirOffset;
    // the end-of-central-directory record is the last 22 bytes
    endOfDirectoryOffset = static_cast<uint32_t>(bytes.size()) - 22;
    Storage.setFile(path, std::move(bytes));
  }

  static size_t sizeOf(ZipFile& zip, const char* name) {
    size_t size = 0;
    EXPECT_TRUE(zip.getInflatedFileSize(name, &size)) << name;
    return size;
  }

  static std::string extract(ZipFile& zip, const char* name) {
    size_t size = 0;
    uint8_t* data = zip.readFileToMemory(name, &size, true);
    if (!data) {
      ADD_FAILURE() << "cannot extract " << name;
      return "";
    }
    std::string text(reinterpret_cast<const char*>(data), size);
    EXPECT_EQ(data[size], '\0');
    free(data);
    return text;
  }

  // Bytes and size of `name` read with `index` (nullptr: the directory scan); "<missing>" when absent.
  std::string readVia(const ZipIndex* index, const std::string& name) const {
    size_t size = 0;
    if (!ZipFile(path, index).getInflatedFileSize(name.c_str(), &size)) return "<missing>";
    size_t memorySize = 0;
    uint8_t* data = ZipFile(path, index).readFileToMemory(name.c_str(), &memorySize, true);
    if (!data) return "<unreadable>";
    std::string bytes(reinterpret_cast<const char*>(data), memorySize);
    free(data);
    VectorSink streamed;
    EXPECT_TRUE(ZipFile(path, index).readFileToStream(name.c_str(), streamed, 64)) << name;
    EXPECT_EQ(streamed.text(), bytes) << name;
    EXPECT_EQ(memorySize, size) << name;
    return std::to_string(size) + ":" + bytes;
  }

  std::vector<std::string> entryNames() const {
    std::vector<std::string> names;
    ZipFile(path).enumerateFileEntries(
        [&names](std::string_view name, uint32_t, uint32_t) { names.emplace_back(name); });
    return names;
  }

  bool touchedCentralDirectory() const {
    return std::any_of(HalFile::readOffsets.begin(), HalFile::readOffsets.end(),
                       [this](size_t offset) { return offset >= centralDirOffset; });
  }

  uint32_t centralDirOffset = 0;
  uint32_t endOfDirectoryOffset = 0;
};

TEST_F(ZipFileTest, ReportsSizesForStoredAndDeflatedEntries) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipFile zip(path);
  EXPECT_EQ(sizeOf(zip, "mimetype"), 20u);
  EXPECT_EQ(sizeOf(zip, "OEBPS/chapter.xhtml"), DEFLATED_TEXT.size());
}

TEST_F(ZipFileTest, ExtractsStoredAndDeflatedEntriesToMemory) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipFile zip(path);
  EXPECT_EQ(extract(zip, "OEBPS/chapter.xhtml"), DEFLATED_TEXT);
  EXPECT_EQ(extract(zip, "mimetype"), "application/epub+zip");
}

TEST_F(ZipFileTest, StreamsEntriesInChunks) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipFile zip(path);
  VectorSink deflated;
  ASSERT_TRUE(zip.readFileToStream("OEBPS/chapter.xhtml", deflated, 16));
  EXPECT_EQ(deflated.text(), DEFLATED_TEXT);
  VectorSink stored;
  ASSERT_TRUE(zip.readFileToStream("mimetype", stored, 7));
  EXPECT_EQ(stored.text(), "application/epub+zip");
}

int stopAfterWrites = 0;
int writesAsked = 0;
bool stopAfterFirstWrite() { return writesAsked++ >= stopAfterWrites; }

TEST_F(ZipFileTest, StoppableSinkEndsTheStreamEarly) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);
  stopAfterWrites = 1;

  for (const char* name : {"mimetype", "OEBPS/chapter.xhtml"}) {
    SCOPED_TRACE(name);
    writesAsked = 0;
    VectorSink out;
    StoppableSink sink(out, &stopAfterFirstWrite);
    EXPECT_TRUE(ZipFile(path).readFileToStream(name, sink, 7, true));
    EXPECT_TRUE(sink.stopped);
    EXPECT_FALSE(sink.failed);
    EXPECT_EQ(writesAsked, 2);
    EXPECT_GT(out.text().size(), 0u);
    EXPECT_LE(out.text().size(), 7u);
  }

  VectorSink whole;
  StoppableSink pass(whole, nullptr);
  EXPECT_TRUE(ZipFile(path).readFileToStream("OEBPS/chapter.xhtml", pass, 7, true));
  EXPECT_FALSE(pass.stopped);
  EXPECT_EQ(whole.text(), DEFLATED_TEXT);
}

TEST_F(ZipFileTest, LookupCacheDoesNotOutliveTheOpenArchive) {
  ZipBuilder before;
  before.addStored("a.txt", "aaaa").addStored("b.txt", "bb");
  install(before);

  ZipFile zip(path);
  EXPECT_EQ(sizeOf(zip, "b.txt"), 2u);

  // replace the archive while the ZipFile lives on; same total length keeps
  // the central directory where the remembered zip details expect it
  ZipBuilder after;
  after.addStored("a.txt", "aa").addStored("b.txt", "bbbb");
  install(after);
  EXPECT_EQ(sizeOf(zip, "b.txt"), 4u);
}

TEST_F(ZipFileTest, ExtractAfterSizeQuerySkipsTheCentralDirectory) {
  ZipBuilder builder;
  builder.addStored("a.txt", "aaaa").addStored("b.txt", "bb").addStored("c.txt", "c");
  install(builder);

  ZipFile zip(path);
  // the lookup is only remembered while the archive stays open
  ASSERT_TRUE(zip.open());
  EXPECT_EQ(sizeOf(zip, "b.txt"), 2u);
  HalFile::readOffsets.clear();
  EXPECT_EQ(extract(zip, "b.txt"), "bb");
  EXPECT_FALSE(touchedCentralDirectory());

  // A different entry is a cache miss and must scan again.
  HalFile::readOffsets.clear();
  EXPECT_EQ(extract(zip, "c.txt"), "c");
  EXPECT_TRUE(touchedCentralDirectory());
}

TEST_F(ZipFileTest, AlternatingLookupsWrapAroundTheDirectoryCursor) {
  ZipBuilder builder;
  builder.addStored("one", "1").addStored("two", "22").addStored("three", "333").addStored("four", "4444");
  install(builder);

  ZipFile zip(path);
  // The cursor only survives while the archive stays open, as it does while
  // an EPUB loads. Each lookup then starts from the previous match, so going
  // backwards forces the scan to run off the end and wrap.
  ASSERT_TRUE(zip.open());
  EXPECT_EQ(sizeOf(zip, "four"), 4u);
  HalFile::readOffsets.clear();
  EXPECT_EQ(sizeOf(zip, "one"), 1u);
  // The scan resumed after "four", hit the end record, and only then wrapped.
  ASSERT_FALSE(HalFile::readOffsets.empty());
  EXPECT_EQ(HalFile::readOffsets.front(), endOfDirectoryOffset);
  EXPECT_EQ(sizeOf(zip, "three"), 3u);
  EXPECT_EQ(sizeOf(zip, "two"), 2u);
  EXPECT_EQ(sizeOf(zip, "four"), 4u);
  EXPECT_EQ(sizeOf(zip, "three"), 3u);
  EXPECT_EQ(sizeOf(zip, "one"), 1u);
}

TEST_F(ZipFileTest, MissingNamesFailWithoutBreakingLaterLookups) {
  ZipBuilder builder;
  builder.addStored("one.txt", "1").addStored("two.txt", "22").addStored("three.txt", "333");
  install(builder);

  ZipFile zip(path);
  ASSERT_TRUE(zip.open());
  size_t size = 0;
  EXPECT_FALSE(zip.getInflatedFileSize("missing.txt", &size));
  // Same length, different bytes; and a prefix of a real name.
  EXPECT_FALSE(zip.getInflatedFileSize("ona.txt", &size));
  EXPECT_FALSE(zip.getInflatedFileSize("one.tx", &size));
  EXPECT_EQ(sizeOf(zip, "two.txt"), 2u);
  // From a cursor in the middle of the directory the miss must wrap once and stop.
  EXPECT_FALSE(zip.getInflatedFileSize("missing.txt", &size));
  EXPECT_EQ(sizeOf(zip, "one.txt"), 1u);
  EXPECT_EQ(nullptr, zip.readFileToMemory("missing.txt"));
}

TEST_F(ZipFileTest, SkipsOversizedNamesAndEntriesWithExtraFieldsAndComments) {
  const std::string longName(300, 'n');
  ZipBuilder builder;
  builder.addStored(longName, "long")
      .addStored("with-extra", "extra", std::string(12, 'x'), "a comment")
      .addStored("plain", "plain!");
  install(builder);

  ZipFile zip(path);
  ASSERT_TRUE(zip.open());
  size_t size = 0;
  EXPECT_FALSE(zip.getInflatedFileSize(longName.c_str(), &size));
  EXPECT_EQ(sizeOf(zip, "plain"), 6u);
  EXPECT_EQ(sizeOf(zip, "with-extra"), 5u);
  EXPECT_EQ(extract(zip, "with-extra"), "extra");
  EXPECT_EQ(extract(zip, "plain"), "plain!");
}

TEST_F(ZipFileTest, PreloadedDirectoryServesLookupsWithoutOpeningTheArchive) {
  ZipBuilder builder;
  builder.addStored("a.txt", "aaaa").addStored("b.txt", "bb");
  install(builder);

  ZipFile zip(path);
  ASSERT_TRUE(zip.loadAllFileStatSlims());
  const int opensAfterPreload = Storage.openCount;
  EXPECT_EQ(sizeOf(zip, "a.txt"), 4u);
  EXPECT_EQ(sizeOf(zip, "b.txt"), 2u);
  EXPECT_EQ(Storage.openCount, opensAfterPreload);
}

TEST_F(ZipFileTest, RejectsArchivesWithoutAnEndOfCentralDirectoryRecord) {
  Storage.setFile(path, std::vector<uint8_t>(64, 0));
  ZipFile zip(path);
  size_t size = 0;
  EXPECT_FALSE(zip.getInflatedFileSize("anything", &size));

  Storage.setFile(path, std::vector<uint8_t>(8, 'P'));
  ZipFile tiny(path);
  EXPECT_FALSE(tiny.getInflatedFileSize("anything", &size));
}

TEST_F(ZipFileTest, RejectsAnEntryTooLargeForItsTrailingNullByte) {
  ZipBuilder builder;
  builder.addDeflated("huge.xhtml", DEFLATED_BYTES, UINT32_MAX);
  install(builder);
  const size_t dataOffset = 30 + std::strlen("huge.xhtml");
  size_t size = 0;
  ZipFile zip(path);
  EXPECT_EQ(zip.readFileToMemory("huge.xhtml", &size, true), nullptr);
  EXPECT_EQ(std::count(HalFile::readOffsets.begin(), HalFile::readOffsets.end(), dataOffset), 0);
}

TEST_F(ZipFileTest, IndexReadsTheSameBytesAsTheScanForEveryEntryOfTheTestEpubs) {
  int books = 0;
  for (const auto& file : std::filesystem::directory_iterator(TEST_EPUB_DIR)) {
    if (file.path().extension() != ".epub") continue;
    books++;
    std::ifstream in(file.path(), std::ios::binary);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
    ASSERT_GE(bytes.size(), 22u) << file.path();
    ASSERT_EQ(std::memcmp(bytes.data() + bytes.size() - 22, "PK\x05\x06", 4), 0) << file.path();
    centralDirOffset = centralDirectoryOffsetOf(bytes);
    Storage.setFile(path, std::move(bytes));

    ZipIndex index;
    ASSERT_TRUE(ZipFile(path).buildIndex(index)) << file.path();
    const std::vector<std::string> names = entryNames();
    EXPECT_EQ(index.size(), names.size()) << file.path();
    for (const auto& name : names) {
      SCOPED_TRACE(file.path().filename().string() + ": " + name);
      const std::string scanned = readVia(nullptr, name);
      EXPECT_EQ(scanned.rfind("<", 0), std::string::npos);
      HalFile::readOffsets.clear();
      EXPECT_EQ(readVia(&index, name), scanned);
      EXPECT_FALSE(touchedCentralDirectory());
    }
    EXPECT_EQ(readVia(&index, "META-INF/encryption.xml"), "<missing>");
    EXPECT_FALSE(index.contains("META-INF/encryption.xml"));
  }
  EXPECT_GE(books, 10);
}

TEST_F(ZipFileTest, IndexMatchesTheScanAcrossReadWindowBoundaries) {
  ZipBuilder builder;
  std::vector<std::string> names;
  for (int i = 0; i < 300; i++) {
    names.push_back("OEBPS/" + std::string(i % 40, 'd') + "/item" + std::to_string(i) + ".xhtml");
    builder.addStored(names.back(), "content " + std::to_string(i), std::string(i % 7 * 5, 'x'),
                      i % 11 == 0 ? "note" : "");
  }
  // An extra field longer than the read window, then a name the scan never matches.
  names.push_back("big-extra");
  builder.addStored(names.back(), "after the big extra", std::string(3000, 'e'));
  const std::string longName(300, 'n');
  builder.addStored(longName, "long");
  names.push_back("OEBPS/chapter.xhtml");
  builder.addDeflated(names.back(), DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()));
  install(builder);

  ZipIndex index;
  ASSERT_TRUE(ZipFile(path).buildIndex(index));
  EXPECT_EQ(index.size(), names.size());
  for (const auto& name : names) {
    SCOPED_TRACE(name);
    const std::string scanned = readVia(nullptr, name);
    HalFile::readOffsets.clear();
    const int opens = Storage.openCount;
    EXPECT_EQ(readVia(&index, name), scanned);
    EXPECT_FALSE(touchedCentralDirectory());
    // size query without an open, then one open each to read into memory and to stream
    EXPECT_EQ(Storage.openCount - opens, 2);
  }
  EXPECT_EQ(readVia(&index, longName), "<missing>");
  EXPECT_EQ(readVia(nullptr, longName), "<missing>");
  EXPECT_EQ(readVia(&index, "OEBPS/item1.xhtml"), "<missing>");
}

TEST_F(ZipFileTest, IndexedReadsScanAgainWhenTheArchiveChanged) {
  ZipBuilder before;
  before.addStored("a.txt", "aaaa").addStored("b.txt", "bbbb");
  ZipIndex index;
  // Each change below meets a fresh index of `before`, which reads without the directory.
  const auto indexBefore = [&] {
    install(before);
    ASSERT_TRUE(ZipFile(path).buildIndex(index));
    HalFile::readOffsets.clear();
    EXPECT_EQ(readVia(&index, "a.txt"), "4:aaaa");
    EXPECT_FALSE(touchedCentralDirectory());
  };

  // Same archive size, entries swapped: the remembered offsets now hold the other name.
  ZipBuilder swapped;
  swapped.addStored("b.txt", "BBBB").addStored("a.txt", "AAAA");
  indexBefore();
  install(swapped);
  VectorSink b;
  ASSERT_TRUE(ZipFile(path, &index).readFileToStream("b.txt", b, 8));
  EXPECT_EQ(b.text(), "BBBB");
  // From the first mismatch on the index is stale: reads scan even where it would match again.
  install(before);
  HalFile::readOffsets.clear();
  EXPECT_EQ(readVia(&index, "a.txt"), "4:aaaa");
  EXPECT_TRUE(touchedCentralDirectory());

  // Same size and offsets, other entry sizes: the local header sizes disagree.
  ZipBuilder resized;
  resized.addStored("a.txt", "aa").addStored("b.txt", "bbbbbb");
  indexBefore();
  install(resized);
  size_t size = 0;
  uint8_t* data = ZipFile(path, &index).readFileToMemory("a.txt", &size);
  ASSERT_NE(data, nullptr);
  EXPECT_EQ(std::string(reinterpret_cast<char*>(data), size), "aa");
  free(data);

  // Another archive size is caught before the local header is read.
  ZipBuilder grown;
  grown.addStored("a.txt", "a longer a").addStored("b.txt", "b");
  indexBefore();
  install(grown);
  VectorSink a;
  ASSERT_TRUE(ZipFile(path, &index).readFileToStream("a.txt", a, 8));
  EXPECT_EQ(a.text(), "a longer a");
}

TEST_F(ZipFileTest, IndexResolvesDuplicateNamesToTheFirstEntryLikeTheScan) {
  // Enough entries that an unstable sort would reorder the duplicates.
  ZipBuilder builder;
  for (int i = 0; i < 60; i++) builder.addStored("img" + std::to_string(i % 20) + ".jpg", "copy " + std::to_string(i));
  install(builder);
  ZipIndex index;
  ASSERT_TRUE(ZipFile(path).buildIndex(index));
  for (int i = 0; i < 20; i++) {
    const std::string name = "img" + std::to_string(i) + ".jpg";
    const std::string first = "copy " + std::to_string(i);
    const std::string expected = std::to_string(first.size()) + ":" + first;
    SCOPED_TRACE(name);
    EXPECT_EQ(readVia(nullptr, name), expected);
    HalFile::readOffsets.clear();
    EXPECT_EQ(readVia(&index, name), expected);
    EXPECT_FALSE(touchedCentralDirectory());
  }
}

TEST_F(ZipFileTest, IndexRefusesDirectoriesItCannotHold) {
  ZipIndex index;
  ZipBuilder tooMany;
  for (int i = 0; i <= ZipIndex::MAX_ENTRIES; i++) tooMany.addStored("f" + std::to_string(i), "x");
  install(tooMany);
  EXPECT_FALSE(ZipFile(path).buildIndex(index));
  EXPECT_EQ(index.size(), 0);

  // The end record claims fewer entries than the directory holds.
  ZipBuilder two;
  two.addStored("a", "1").addStored("b", "2");
  std::vector<uint8_t> bytes = two.build();
  bytes[bytes.size() - 22 + 10] = 1;
  Storage.setFile(path, bytes);
  EXPECT_FALSE(ZipFile(path).buildIndex(index));
  // ... or more.
  bytes[bytes.size() - 22 + 10] = 3;
  Storage.setFile(path, bytes);
  EXPECT_FALSE(ZipFile(path).buildIndex(index));

  Storage.setFile(path, std::vector<uint8_t>(64, 0));
  EXPECT_FALSE(ZipFile(path).buildIndex(index));
}

TEST_F(ZipFileTest, IndexIsNotBuiltFromADirectoryCutShortByAFailedRead) {
  ZipBuilder builder;
  for (int i = 0; i < 100; i++) builder.addStored("OEBPS/item" + std::to_string(i) + ".xhtml", "x");
  install(builder);
  ZipIndex index;
  ASSERT_TRUE(ZipFile(path).buildIndex(index));
  // The end record (in the last 1 KB) and the first read window of the directory arrive, reads between them fail.
  HalFile::failReadsFrom = centralDirOffset + 1;
  HalFile::failReadsTo = endOfDirectoryOffset + 22 - 1024;
  EXPECT_FALSE(ZipFile(path).buildIndex(index));
  EXPECT_EQ(index.size(), 0);
}

TEST_F(ZipFileTest, IndexReadsEntriesWithDataDescriptorsWithoutTheDirectory) {
  ZipBuilder builder;
  builder.addStored("mimetype", "application/epub+zip")
      .addDeflated("OEBPS/chapter.xhtml", DEFLATED_BYTES, static_cast<uint32_t>(DEFLATED_TEXT.size()), true)
      .addStored("META-INF/encryption.xml", "<encryption/>");
  install(builder);
  ZipIndex index;
  ASSERT_TRUE(ZipFile(path).buildIndex(index));
  EXPECT_TRUE(index.contains("META-INF/encryption.xml"));
  for (const std::string name : {"mimetype", "OEBPS/chapter.xhtml", "META-INF/encryption.xml"}) {
    SCOPED_TRACE(name);
    const std::string scanned = readVia(nullptr, name);
    EXPECT_EQ(scanned.rfind("<", 0), std::string::npos);
    HalFile::readOffsets.clear();
    EXPECT_EQ(readVia(&index, name), scanned);
    EXPECT_FALSE(touchedCentralDirectory());
  }
  EXPECT_EQ(readVia(&index, "OEBPS/chapter.xhtml"), std::to_string(DEFLATED_TEXT.size()) + ":" + DEFLATED_TEXT);
}

}  // namespace
