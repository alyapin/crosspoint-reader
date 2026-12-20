#pragma once

// Page-turn timings for release builds. Off unless /.crosspoint/perf.on exists;
// then rows collect in RAM and go to /.crosspoint/perf.csv only while the reader
// is idle or closing. Off costs one bool check per hook.

#include <atomic>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace perftrace {

enum class Kind : uint8_t { Turn, Open, Wake };

struct Row {
  Kind kind = Kind::Turn;
  bool half = false;  // HALF refresh asked for, else FAST
  uint16_t mhz = 0;
  uint16_t spiMhz = 0;
  const char* panel = "";
  uint32_t inputMs = 0;  // press committed; open: reader entered; wake: boot
  uint32_t startMs = 0;  // render start
  uint32_t glassMs = 0;  // the page's last waveform done
  // Stage durations in ms; columns of the same names in the CSV. A gray pass skipped for a queued turn
  // shows as gray_show=0 on an anti-aliased page; cleanup is the baseline resync, ~0 on UC8179.
  uint32_t load = 0, prewarm = 0, bw = 0, display = 0, wait = 0, gray = 0, grayShow = 0, cleanup = 0, save = 0;
};

inline constexpr char CSV_HEADER[] =
    "kind,input_ms,start_ms,load,prewarm,bw,display,wait,gray,gray_show,cleanup,save,glass,mode,mhz,spi_mhz,panel\n";

// One CSV line with its newline; the length written, 0 when it does not fit.
inline size_t formatRow(char* buf, const size_t size, const Row& r) {
  static constexpr const char* KINDS[] = {"turn", "open", "wake"};
  const uint32_t glass = r.glassMs >= r.inputMs ? r.glassMs - r.inputMs : 0;
  const int n = snprintf(buf, size,
                         "%s,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32
                         ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%s,%u,%u,%s\n",
                         KINDS[static_cast<uint8_t>(r.kind)], r.inputMs, r.startMs, r.load, r.prewarm, r.bw, r.display,
                         r.wait, r.gray, r.grayShow, r.cleanup, r.save, glass, r.half ? "half" : "fast",
                         static_cast<unsigned>(r.mhz), static_cast<unsigned>(r.spiMhz), r.panel);
  return n > 0 && static_cast<size_t>(n) < size ? static_cast<size_t>(n) : 0;
}

// Fixed FIFO; when full, the oldest row gives way.
template <size_t N>
class Ring {
 public:
  void push(const Row& row) {
    rows[(head + count) % N] = row;
    if (count < N) {
      count++;
    } else {
      head = (head + 1) % N;
    }
  }
  const Row* front() const { return count == 0 ? nullptr : &rows[head]; }
  void dropFront() {
    if (count == 0) return;
    head = (head + 1) % N;
    count--;
  }
  size_t size() const { return count; }

 private:
  Row rows[N];
  size_t head = 0;
  size_t count = 0;
};

inline constexpr size_t NO_REPAIR = SIZE_MAX;
inline constexpr size_t MAX_CSV_BYTES = 256 * 1024;

// A file still waiting for its cut keeps its name, so the cut lands on the fragment, not on a fresh file.
// A file whose head (its first bytes) is not the current header has older columns and goes too.
inline bool rotateDue(const size_t size, const size_t repairAt, const char* head = CSV_HEADER) {
  return repairAt == NO_REPAIR &&
         (size >= MAX_CSV_BYTES || (size != 0 && strncmp(head, CSV_HEADER, sizeof(CSV_HEADER) - 1) != 0));
}

// Writes the header (into an empty file) and the queued rows, dropping each row once it is in.
// A short write cuts the file back to its last complete line and leaves the rest queued: false.
// A cut that fails leaves its offset in repairAt; nothing is appended until a later call cuts there.
template <typename File, size_t N>
bool appendRows(File& file, Ring<N>& ring, size_t& repairAt) {
  if (repairAt != NO_REPAIR) {
    if (repairAt > file.fileSize() || !file.truncate(repairAt)) return false;
    repairAt = NO_REPAIR;
  }
  size_t complete = file.fileSize();
  const auto put = [&](const char* text, const size_t n) {
    if (file.write(text, n) == n) {
      complete += n;
      return true;
    }
    if (!file.truncate(complete)) repairAt = complete;
    return false;
  };
  if (complete == 0 && !put(CSV_HEADER, sizeof(CSV_HEADER) - 1)) return false;
  char line[192];
  while (const Row* row = ring.front()) {
    const size_t n = formatRow(line, sizeof(line), *row);
    if (n != 0 && !put(line, n)) return false;
    ring.dropFront();
  }
  return true;
}

// Press time of queued page turns. The loop task stamps and publishes, the render task takes.
class TurnInput {
 public:
  // A press joins the turn queue. The stamp restarts whenever the queue was empty, so a
  // cancelled or cleared queue never lends its time to a later turn.
  void queued(const uint32_t nowMs, const bool queueWasEmpty) {
    if (queueWasEmpty) queuedMs = nowMs;
  }
  // The queue was applied. Only a turn that moved the page publishes its press; an earlier
  // press still waiting for its render keeps its place.
  void applied(const bool turned) {
    uint32_t none = 0;
    if (turned && queuedMs != 0) published.compare_exchange_strong(none, queuedMs);
    queuedMs = 0;
  }
  // Render start: the press this render answers, 0 when none.
  uint32_t take() { return published.exchange(0); }

 private:
  uint32_t queuedMs = 0;
  std::atomic<uint32_t> published{0};
};

// The reader flushes once this long has passed since the last page render.
inline constexpr uint32_t FLUSH_IDLE_MS = 2000;

extern bool enabled;
extern Row current;  // the render in flight (render task)
extern TurnInput turnInput;

// Reads the flag file: at boot and when a book opens.
void refresh();
void openReader();  // refresh(), then time the open until the first page
void noteWake();    // the next book open follows a deep-sleep wake
// Appends the buffered rows to the CSV. Only from idle or exit paths, never a page turn.
void flush();
uint32_t nowMs();
void beginRender();
void endRender(uint32_t saveStartMs);

inline uint32_t now() { return enabled ? nowMs() : 0; }
inline void begin() {
  if (enabled) beginRender();
}
inline void loaded() {
  if (enabled) current.load = nowMs() - current.startMs;
}
inline void setHalf(const bool half) {
  if (enabled) current.half = half;
}
inline void stages(const uint32_t prewarm, const uint32_t bw, const uint32_t display, const uint32_t wait,
                   const uint32_t gray, const uint32_t grayShow, const uint32_t cleanup, const uint32_t glassMs) {
  if (!enabled) return;
  current.prewarm = prewarm;
  current.bw = bw;
  current.display = display;
  current.wait = wait;
  current.gray = gray;
  current.grayShow = grayShow;
  current.cleanup = cleanup;
  current.glassMs = glassMs;
}
inline void end(const uint32_t saveStartMs) {
  if (enabled) endRender(saveStartMs);
}

}  // namespace perftrace
