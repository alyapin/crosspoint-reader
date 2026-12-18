#pragma once

#include <ContentProtection.h>
#include <Print.h>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Epub/BookMetadataCache.h"
#include "Epub/css/CssParser.h"

class ZipFile;
class ZipIndex;

class Epub {
 public:
  struct SyncMetadata {
    std::string isbn;
    std::string asin;
    std::string series;
    std::optional<float> seriesIndex;
  };

 private:
  // the ncx file (EPUB 2)
  std::string tocNcxItem;
  // the nav file (EPUB 3)
  std::string tocNavItem;
  // where is the EPUBfile?
  std::string filepath;
  // The ZIP the book is read from: the file itself, or for FB2 the EPUB
  // transcoded into the cache. Identity (cache key, path) stays `filepath`.
  std::string archivePath;
  // Directory of archivePath read at load(); null when not built or once it stopped matching the archive.
  mutable std::unique_ptr<ZipIndex> zipIndex;
  // the base path for items in the EPUB file
  std::string contentBasePath;
  // Uniq cache key based on filepath
  std::string cachePath;
  // Spine and TOC cache
  std::unique_ptr<BookMetadataCache> bookMetadataCache;
  // CSS parser for styling
  std::unique_ptr<CssParser> cssParser;
  // CSS files
  std::vector<std::string> cssFiles;
  // Optional encrypted-entry accessor. Entries are decoded in memory and stay
  // encrypted at rest. Null when the accessor is not needed or unavailable.
  std::unique_ptr<freeink::content::ContentDecryptor> decryptor;
  // User-presentable reason the encrypted-entry accessor could not be opened.
  std::string protectionError;

  bool findContentOpfFile(std::string* contentOpfFile, ZipFile* sharedZip = nullptr) const;
  bool parseContentOpf(BookMetadataCache::BookMetadata& bookMetadata, bool writeSpineEntries = true,
                       bool metadataOnly = false, ZipFile* sharedZip = nullptr);
  bool generateThumbBmpForCover(int height, const std::string& coverImageHref, int otherHeight = 0) const;
  bool openProtection();
  bool ensureArchive(bool mayConvert = false);
  bool parseTocNcxFile() const;
  bool parseTocNavFile() const;
  void discoverCssFilesFromZip();
  CssParser::ParseResult parseCssFiles(CssParser::CacheStatus existingCacheStatus) const;

 public:
  explicit Epub(std::string filepath, const std::string& cacheDir);
  ~Epub();
  std::string& getBasePath() { return contentBasePath; }
  // Only the reader passes mayConvertFb2: an FB2 is converted (or converted again
  // after a converter change) nowhere else. indexArchive keeps the archive directory
  // in memory (up to 12 KB) for the reader's lookups.
  bool load(bool buildIfMissing = true, bool skipLoadingCss = false, bool mayConvertFb2 = false,
            bool indexArchive = false);
  bool loadMetadata(std::string& title, std::string& author);
  bool loadSyncMetadata(SyncMetadata& metadata);
  bool clearCache() const;
  void setupCacheDir() const;
  // FB2 is read from an EPUB converted into the cache (Fb2Cache). Opening a book an
  // older converter wrote converts it again and leaves the reading position as a
  // pending book fraction (fb2.pos), cleared once the reader saves a position in
  // the new layout.
  bool isFb2() const { return archivePath != filepath; }
  bool fb2NeedsConversion() const;  // no current archive yet
  uint8_t fb2ArchiveVersion() const;
  bool saveFb2Position(float fraction, uint8_t version) const;
  bool peekFb2Position(float& fraction, uint8_t& version) const;
  bool clearFb2Position() const;
  const std::string& getCachePath() const;
  const std::string& getPath() const;
  // Empty unless the encrypted-entry accessor failed to open.
  const std::string& getProtectionError() const { return protectionError; }
  const std::string& getTitle() const;
  const std::string& getAuthor() const;
  const std::string& getLanguage() const;
  std::string getCoverBmpPath(bool cropped = false, bool originalThresholds = false) const;
  bool generateCoverBmp(bool cropped = false, bool originalThresholds = false) const;
  std::string getThumbBmpPath() const;
  std::string getThumbBmpPath(int height) const;
  bool generateThumbBmp(int height) const;
  // Locate the cover without building spine, TOC, or reading caches. A missing
  // otherHeight thumb is made too, from the same extracted cover.
  bool generateThumbBmpFromSource(int height, int otherHeight = 0);
  uint8_t* readItemContentsToBytes(const std::string& itemHref, size_t* size = nullptr,
                                   bool trailingNullByte = false) const;
  bool readItemContentsToStream(const std::string& itemHref, Print& out, size_t chunkSize,
                                bool allowEarlyStop = false) const;
  // Extract an item to a file on SD. On failure the partial file is removed.
  bool extractItemToFile(const std::string& itemHref, const std::string& destPath) const;
  bool getItemSize(const std::string& itemHref, size_t* size) const;
  BookMetadataCache::SpineEntry getSpineItem(int spineIndex) const;
  BookMetadataCache::TocEntry getTocItem(int tocIndex) const;
  int getSpineItemsCount() const;
  int getTocItemsCount() const;
  int getSpineIndexForTocIndex(int tocIndex) const;
  int getTocIndexForSpineIndex(int spineIndex) const;
  size_t getCumulativeSpineItemSize(int spineIndex) const;
  // All of getCumulativeSpineItemSize() at once; false (out empty) if unavailable.
  bool getCumulativeSpineItemSizes(std::vector<uint32_t>& out) const;
  // First spine index whose cumulative size reaches `bytes`, or -1 past the end.
  int getSpineIndexForSize(size_t bytes) const;
  int getSpineIndexForTextReference() const;

  size_t getBookSize() const;
  float calculateProgress(int currentSpineIndex, float currentSpineRead) const;
  CssParser* getCssParser() const { return cssParser.get(); }
  int resolveHrefToSpineIndex(const std::string& href) const;
};
