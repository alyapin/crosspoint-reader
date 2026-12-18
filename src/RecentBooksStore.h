#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "util/RecentBookCache.h"

struct RecentBook {
  std::string path;
  std::string title;
  std::string author;
  std::string coverBmpPath;
  mutable RecentBookCache cache;  // Home's, against RecentBooksStore::filesEpoch()

  bool operator==(const RecentBook& other) const { return path == other.path; }
};

class RecentBooksStore : public PersistableStore<RecentBooksStore> {
 public:
  static constexpr int MAX_RECENT_BOOKS = 10;

 private:
  std::vector<RecentBook> recentBooks;
  static inline std::atomic<uint32_t> filesEpoch_{1};

  RecentBooksStore() = default;
  ~RecentBooksStore() = default;

  friend class PersistableStore<RecentBooksStore>;

 public:
  static const char* getFilePath() { return "/.crosspoint/recent.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  // Add a book to the recent list (moves to front if already exists)
  void addBook(const std::string& path, const std::string& title, const std::string& author,
               const std::string& coverBmpPath);

  void updateBook(const std::string& path, const std::string& title, const std::string& author,
                  const std::string& coverBmpPath);

  // Remove the entry whose path matches (used when a book is removed from recents or finished/read).
  // Returns true if an entry was found and removed (no-op + false otherwise).
  // Persistence is best-effort: a failed save is logged, not reflected in the return.
  bool removeByPath(const std::string& path);

  // Repoint an entry's path (and coverBmpPath, if it lived under the old cache dir) after the
  // backing file and cache dir were moved on disk. No-op if no entry matches oldPath.
  // Persists on success. Keeps the entry's list position (does not reorder).
  void updatePath(const std::string& oldPath, const std::string& newPath, const std::string& oldCachePath,
                  const std::string& newCachePath);

  // True if the book's backing file is no longer present on the SD card.
  static bool isMissing(const RecentBook& book);

  // Remove entries whose backing file is no longer on the SD card.
  // Returns true if any entry was removed. Does not persist — caller decides.
  bool pruneMissing();

  // A book file or a book cache may have been removed or replaced (a delete, an
  // upload, a cleared cache): Home looks its books up on the card again.
  static void noteFilesChanged() { filesEpoch_.fetch_add(1, std::memory_order_relaxed); }
  static uint32_t filesEpoch() { return filesEpoch_.load(std::memory_order_relaxed); }

  // The reader's saved position for path, read with the book it has open, for
  // Home's cache; nullptr when it has none, so Home reads it from the card.
  void notePosition(const std::string& path, const BookPosition* position);

  // Get the list of recent books (most recent first)
  const std::vector<RecentBook>& getBooks() const { return recentBooks; }

  // Get the count of recent books
  int getCount() const { return static_cast<int>(recentBooks.size()); }
};

// Helper macro to access recent books store
#define RECENT_BOOKS RecentBooksStore::getInstance()
