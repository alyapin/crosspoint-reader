#pragma once

// Page-turn timings for release builds. Off unless /.crosspoint/perf.on exists;
// then rows collect in RAM and go to /.crosspoint/perf.csv only while the reader
// is idle or closing. Off costs one bool check per hook.

#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace perftrace {

enum class Kind : uint8_t { Turn, Open, Wake };

struct Row {
  Kind kind = Kind::Turn;
  bool half = false;  // HALF refresh asked for, else FAST
  uint16_t mhz = 0;
  uint32_t inputMs = 0;  // press committed; open: reader entered; wake: boot
  uint32_t startMs = 0;  // render start
  uint32_t glassMs = 0;  // the page's last waveform done
  // Stage durations in ms; columns of the same names in the CSV.
  uint32_t load = 0, prewarm = 0, bw = 0, display = 0, wait = 0, gray = 0, grayShow = 0, cleanup = 0, save = 0;
};

inline constexpr char CSV_HEADER[] =
    "kind,input_ms,start_ms,load,prewarm,bw,display,wait,gray,gray_show,cleanup,save,glass,mode,mhz\n";

// One CSV line with its newline; the length written, 0 when it does not fit.
inline size_t formatRow(char* buf, const size_t size, const Row& r) {
  static constexpr const char* KINDS[] = {"turn", "open", "wake"};
  const uint32_t glass = r.glassMs >= r.inputMs ? r.glassMs - r.inputMs : 0;
  const int n =
      snprintf(buf, size,
               "%s,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32
               ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%s,%u\n",
               KINDS[static_cast<uint8_t>(r.kind)], r.inputMs, r.startMs, r.load, r.prewarm, r.bw, r.display, r.wait,
               r.gray, r.grayShow, r.cleanup, r.save, glass, r.half ? "half" : "fast", static_cast<unsigned>(r.mhz));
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
  bool pop(Row& out) {
    if (count == 0) return false;
    out = rows[head];
    head = (head + 1) % N;
    count--;
    return true;
  }
  size_t size() const { return count; }

 private:
  Row rows[N];
  size_t head = 0;
  size_t count = 0;
};

// The reader flushes once this long has passed since the last page render.
inline constexpr uint32_t FLUSH_IDLE_MS = 2000;

extern bool enabled;
extern Row current;              // the render in flight (render task)
extern uint32_t pendingInputMs;  // oldest press not yet rendered, 0 = none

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
inline void noteInput() {
  if (enabled && pendingInputMs == 0) pendingInputMs = nowMs();
}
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
