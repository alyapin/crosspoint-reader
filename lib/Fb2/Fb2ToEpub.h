#pragma once

// Adapted from guloff/folio-firmware (MIT)

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Transcodes a FictionBook 2 document into an EPUB 2 package, streaming.
//
// FB2 is one XML file: <description> metadata, a main <body> of nested
// <section>s, optional note bodies (<body name="notes">) and images as base64
// <binary> elements. Rather than a second reader, the book is rewritten into
// the EPUB the existing pipeline lays out, so FB2 gets the EPUB reader's TOC,
// links, highlights and dictionary as they are.
//
// The input is read twice. The first pass writes nothing but runs the same
// layout decisions, recording which file every id lands in, the TOC and the
// image types; the second writes the files, so links into later files (the
// notes) resolve without holding the book in memory. Memory is the expat
// parser plus those tables: one entry per element id, binary and TOC entry.
class Fb2ToEpub {
 public:
  // Bump when the output changes the book's files: books converted before are
  // converted again on their next open, and the reading position moves over.
  static constexpr uint8_t FORMAT_VERSION = 4;

  // Receives the EPUB's files one at a time, in package order.
  class Output {
   public:
    virtual ~Output() = default;
    virtual bool beginFile(const char* name) = 0;
    virtual bool write(const char* data, size_t len) = 0;
    virtual bool endFile() = 0;
  };

  // Returns false to stop the stream early (not an error).
  using Sink = bool (*)(void* ctx, const char* data, size_t len);

  // The FB2 document, streamable from its start more than once.
  class Input {
   public:
    virtual ~Input() = default;
    virtual bool stream(Sink sink, void* ctx) = 0;
  };

  struct Metadata {
    std::string title;
    std::vector<std::string> authors;
    std::string language;
    std::string coverId;  // <binary> id from <coverpage>, without '#'
  };

  // Reads <description> only and stops after it.
  static bool readMetadata(Input& input, Metadata& out);

  // Writes the <coverpage> image into `out` as one file, "cover.jpg" or
  // "cover.png", decoding its <binary> as it streams past, and stops there.
  // Returns the extension, or nullptr without a cover, with an image the reader
  // cannot draw, or on a read or write error. For covers of books not converted yet.
  static const char* readCover(Input& input, Output& out);

  // Writes the whole EPUB into `out`. False when the input is not a
  // FictionBook with content, or when reading or `out` fails. A document cut
  // short by an XML error converts up to the error.
  bool convert(Input& input, Output& out);

  const Metadata& metadata() const { return meta; }

  // A <section> starts a new file once the current one holds this much text;
  // a top-level section of the main body starts one whenever the current file has content.
  static constexpr size_t MAIN_SPLIT_BYTES = 2 * 1024;
  static constexpr size_t NOTES_SPLIT_BYTES = 32 * 1024;
  // Past this, a file is also split between top-level paragraphs.
  static constexpr size_t MAX_FILE_BYTES = 96 * 1024;
  // Short top-level sections stop getting a file of their own once the book has
  // this many, so a book of thousands of them keeps the reader's per-file tables
  // (spine, ZIP directory) small.
  static constexpr uint16_t MAX_OWN_PAGE_FILES = 512;

  // Bounds on the per-book tables, far above real books. Past MAX_FILES or
  // MAX_DEPTH the book ends there, as at an XML error; ids, images, TOC entries
  // and authors past their limits are dropped, so links to them stay plain text.
  static constexpr uint16_t MAX_FILES = 8192;
  static constexpr size_t MAX_DEPTH = 256;
  static constexpr size_t MAX_IDS = 16384;
  static constexpr size_t MAX_ID_BYTES = 64;
  static constexpr size_t MAX_BINARIES = 2048;
  static constexpr size_t MAX_TOC_ENTRIES = 4096;
  static constexpr size_t MAX_LABEL_BYTES = 200;
  static constexpr size_t MAX_BOLD_TITLE_CHARS = 80;
  // The book's own contents page, read to case TOC labels as it does: its first lines, so many
  // and in so many bytes of their letters and digits.
  static constexpr size_t MAX_CONTENTS_LINES = 128;
  static constexpr size_t MAX_CONTENTS_BYTES = 4096;
  static constexpr size_t MAX_AUTHORS = 16;
  static constexpr size_t MAX_METADATA_BYTES = 512;

  struct Binary {
    uint16_t index;
    const char* extension;  // nullptr: not an image the reader can show
    bool written = false;   // a binary repeating an id is not written again
  };
  struct TocEntry {
    uint16_t file;
    uint8_t depth;
    std::string anchor;  // empty: the entry starts its file
    std::string label;
  };

 private:
  struct Pass;
  friend struct Pass;

  Metadata meta;
  std::unordered_map<std::string, uint16_t> idFile;  // element id -> content file number
  std::unordered_map<std::string, Binary> binaries;
  std::vector<TocEntry> toc;
  uint16_t fileCount = 0;

  // A book without <title>s (calibre writes headings as bold paragraphs) gets them from its
  // sections' opening lines: one or two short paragraphs wholly in <strong>. The measuring pass
  // picks them, the writing pass sets them as titles. A book with titles is measured again
  // without them, so it converts as it would without this.
  struct BoldTitle {
    uint32_t section;   // main-body section, counted from 1
    uint16_t entry;     // its TOC entry
    uint16_t capitals;  // where the entry's label is in capitals, cased later as the contents page has it
    uint8_t lines;
  };
  static constexpr uint16_t NO_CAPITALS = UINT16_MAX;
  std::vector<BoldTitle> boldTitles;
  std::string contents;  // the contents page: each line's letters and digits, a line each
  bool findBoldTitles = true;
  bool sectionTitles = false;  // a main-body section has a <title>
  const Binary* cover = nullptr;
  bool coverInBody = false;  // the main body opens with the cover image
  bool coverPage() const { return cover && !coverInBody; }

  // Plain-text note markers ("часов1.", "скрининг[1]") are raised only in a book that
  // has no real note links and numbers them in a run at least this long.
  static constexpr uint16_t MIN_MARKER_RUN = 5;
  bool noteLinks = false;
  uint16_t bareMarkerRun = 0;
  uint16_t bracketMarkerRun = 0;
  bool bareMarkers() const { return !noteLinks && bareMarkerRun >= MIN_MARKER_RUN; }
  bool bracketMarkers() const { return !noteLinks && bracketMarkerRun >= MIN_MARKER_RUN; }

  void shapeBoldToc();
  bool writeOpf(Output& out) const;
  bool writeNcx(Output& out) const;
};
