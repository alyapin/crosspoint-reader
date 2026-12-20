#pragma once

// Page-turn, screen and boot timings for release builds. Off unless /.crosspoint/perf.on
// exists; then rows collect in RAM and go to /.crosspoint/perf.csv only while the device
// is idle or before it sleeps. Off costs one bool check per hook.

#include <atomic>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace perftrace {

enum class Kind : uint8_t { Turn, Open, Wake, Screen, Boot };
enum class Mode : uint8_t { Fast, Half, Full };

inline constexpr size_t NAME_BYTES = 24;

struct Row {
  Kind kind = Kind::Turn;
  Mode mode = Mode::Fast;  // the refresh asked for; screen and boot: the heaviest in the frame
  uint16_t mhz = 0;
  uint16_t spiMhz = 0;
  const char* panel = "";
  char name[NAME_BYTES] = "";  // screen: the activity; boot: the wake cause
  uint32_t inputMs = 0;  // press committed; open: reader entered; wake and boot: boot; screen: screen change began
  uint32_t startMs = 0;  // render start; boot: storage mount start
  uint32_t glassMs = 0;  // the page's last waveform done; screen and boot: the frame's render done
  // Stage durations in ms; columns of the same names in the CSV. A gray pass skipped for a queued turn
  // shows as gray_show=0 on an anti-aliased page; cleanup is the baseline resync, ~0 on UC8179.
  // screen: bw is the drawing before the first display call, display the time in display calls.
  // boot: load is the storage mount, prewarm settings and stores, bw display and fonts setup, wait the
  // routing to the first screen (a splash painted there included); start_ms plus these is the end of setup.
  // bw splits into gray (display begin), gray_show (built-in fonts), cleanup (SD font scan) and save
  // (loading the chosen SD font). display and glass come from the first frame painted after boot.
  uint32_t load = 0, prewarm = 0, bw = 0, display = 0, wait = 0, gray = 0, grayShow = 0, cleanup = 0, save = 0;
};

inline constexpr char CSV_HEADER[] =
    "kind,input_ms,start_ms,load,prewarm,bw,display,wait,gray,gray_show,cleanup,save,glass,mode,mhz,spi_mhz,panel,"
    "name\n";
inline constexpr size_t LINE_BYTES = 224;

// One CSV line with its newline; the length written, 0 when it does not fit.
inline size_t formatRow(char* buf, const size_t size, const Row& r) {
  static constexpr const char* KINDS[] = {"turn", "open", "wake", "screen", "boot"};
  static constexpr const char* MODES[] = {"fast", "half", "full"};
  const uint32_t glass = r.glassMs >= r.inputMs ? r.glassMs - r.inputMs : 0;
  const int n = snprintf(buf, size,
                         "%s,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32
                         ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%s,%u,%u,%s,%s\n",
                         KINDS[static_cast<uint8_t>(r.kind)], r.inputMs, r.startMs, r.load, r.prewarm, r.bw, r.display,
                         r.wait, r.gray, r.grayShow, r.cleanup, r.save, glass, MODES[static_cast<uint8_t>(r.mode)],
                         static_cast<unsigned>(r.mhz), static_cast<unsigned>(r.spiMhz), r.panel, r.name);
  return n > 0 && static_cast<size_t>(n) < size ? static_cast<size_t>(n) : 0;
}

// A frame the render task paints, captured before its render.
struct Frame {
  char name[NAME_BYTES] = "";
  bool reader = false;   // the book reader, whose pages are page rows
  uint32_t visit = 0;    // ActivityManager's screen visit
  uint32_t inputMs = 0;  // the screen change was queued
  uint32_t startMs = 0;
};

// The display calls a frame made; count is its panel refreshes.
struct Displays {
  uint16_t count = 0;
  uint32_t firstStartMs = 0;
  uint32_t totalMs = 0;
  Mode mode = Mode::Fast;
};

inline Row screenRow(const Frame& f, const Displays& d, const uint32_t endMs) {
  Row r;
  r.kind = Kind::Screen;
  r.mode = d.mode;
  snprintf(r.name, sizeof(r.name), "%s", f.name);
  r.inputMs = f.inputMs;
  r.startMs = f.startMs;
  r.bw = d.firstStartMs >= f.startMs ? d.firstStartMs - f.startMs : 0;
  r.display = d.totalMs;
  r.glassMs = endMs;
  return r;
}

// Which painted frames make rows: the first frame since boot closes the boot row, and the first
// frame of each later screen visit is a screen row unless the book reader drew it. Only render-task
// frames count: screens painted from onEnter (boot splash, sleep, BMP viewer) have no row.
class Frames {
 public:
  bool firstSinceBoot(const Displays& d) {
    if (d.count == 0 || painted_) return false;
    painted_ = true;
    return true;
  }
  bool firstOfVisit(const Frame& f, const Displays& d) {
    if (d.count == 0 || f.reader || f.visit == visit_) return false;
    visit_ = f.visit;
    return true;
  }

 private:
  bool painted_ = false;
  uint32_t visit_ = 0;  // visit 0, the screen launched at boot, is the boot row's
};

// Stamps setup() takes, in ms; see Row for the boot columns.
struct Boot {
  const char* cause = "";
  uint32_t sdStartMs = 0, sdMs = 0, storesMs = 0, fontsMs = 0, routeMs = 0;
  uint32_t displayMs = 0, builtinFontsMs = 0, sdFontScanMs = 0, sdFontLoadMs = 0;  // parts of fontsMs
};

inline Row bootRow(const Boot& b, const Row& firstFrame) {
  Row r;
  r.kind = Kind::Boot;
  r.mode = firstFrame.mode;
  r.mhz = firstFrame.mhz;
  r.spiMhz = firstFrame.spiMhz;
  r.panel = firstFrame.panel;
  snprintf(r.name, sizeof(r.name), "%s", b.cause);
  r.startMs = b.sdStartMs;
  r.load = b.sdMs;
  r.prewarm = b.storesMs;
  r.bw = b.fontsMs;
  r.gray = b.displayMs;
  r.grayShow = b.builtinFontsMs;
  r.cleanup = b.sdFontScanMs;
  r.save = b.sdFontLoadMs;
  r.wait = b.routeMs;
  r.display = firstFrame.display;
  r.glassMs = firstFrame.glassMs;
  return r;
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
  char line[LINE_BYTES];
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
// End of setup's routing; the boot row waits for the first painted frame.
void noteBoot(const Boot& boot);
// Render task, under the render lock, after a frame: a screen row and the boot row's frame.
void framePainted(const Frame& frame, const Displays& displays, uint32_t endMs);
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
  if (enabled) current.mode = half ? Mode::Half : Mode::Fast;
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
