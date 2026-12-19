#pragma once

#include <cstdint>
#include <optional>

// A reading position as progress.bin stores it.
struct ProgressRecord {
  int spine = 0;
  int page = 0;
  int pageCount = 0;
  std::optional<uint32_t> visibleOffset;
};

// The position of the page last drawn, written once the page is on the panel: in the next loop frame
// with no input to act on, and on exit and sleep. Pages drawn before that write only replace it.
class DeferredProgress {
 public:
  // After a page is drawn. shownPageCount is the chapter's laid-out page count; it is compared with
  // the count last written (an estimate while the chapter builds), so a building chapter is written
  // again on every page, as before the write was deferred.
  void noteShown(const ProgressRecord& record, const int shownPageCount) {
    if (record.spine == savedSpine && record.page == savedPage && shownPageCount == savedPageCount) {
      pending.reset();
      return;
    }
    pending = record;
  }

  // write(record) returns false on failure; a failed position stays pending for the next flush.
  template <typename Write>
  void flush(Write&& write) {
    if (!pending) return;
    const ProgressRecord record = *pending;
    if (!write(record)) {
      forgetSaved();
      return;
    }
    pending.reset();
    savedSpine = record.spine;
    savedPage = record.page;
    savedPageCount = record.pageCount;
  }

  // The current position was written directly; the pending one is older.
  void supersede() { pending.reset(); }

  // After any failed write: ProgressFile removes the old file before its rename, so the position last
  // written may be gone and must be written again even when its page is drawn again.
  void forgetSaved() { savedSpine = savedPage = savedPageCount = -1; }

 private:
  std::optional<ProgressRecord> pending;
  int savedSpine = -1;
  int savedPage = -1;
  int savedPageCount = -1;
};
