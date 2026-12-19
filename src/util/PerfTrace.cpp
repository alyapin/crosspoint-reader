#include "PerfTrace.h"

#include <Arduino.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

namespace perftrace {
namespace {
constexpr const char* FLAG_PATH = "/.crosspoint/perf.on";
constexpr const char* CSV_PATH = "/.crosspoint/perf.csv";
constexpr const char* OLD_CSV_PATH = "/.crosspoint/perf.old.csv";
constexpr size_t RING_ROWS = 32;

// Allocated the first time tracing is on, then kept until reboot.
std::unique_ptr<Ring<RING_ROWS>> ring;
bool openPending = false;
bool writeFailed = false;  // until the next page render: an idle reader must not retry every frame
size_t repairAt = NO_REPAIR;
bool openAfterWake = false;
bool wakePending = false;
uint32_t openMs = 0;
}  // namespace

bool enabled = false;
Row current;
TurnInput turnInput;

void refresh() {
  enabled = Storage.exists(FLAG_PATH);
  if (enabled && !ring) ring = makeUniqueNoThrow<Ring<RING_ROWS>>();
  if (!ring) enabled = false;
}

void openReader() {
  refresh();
  openPending = true;
  openAfterWake = wakePending;
  wakePending = false;
  openMs = millis();
}

void noteWake() { wakePending = true; }

uint32_t nowMs() { return millis(); }

void beginRender() {
  current = Row{};
  current.inputMs = turnInput.take();
  current.startMs = millis();
#ifndef SIMULATOR
  current.mhz = getCpuFrequencyMhz();
  current.spiMhz = display.spiHz() / 1000000;
  current.panel = display.controllerName();
#endif
}

// Only page renders reach here; one with no press behind it (an overlay closing) is not a turn.
void endRender(const uint32_t saveStartMs) {
  writeFailed = false;
  current.save = millis() - saveStartMs;
  if (current.glassMs == 0) current.glassMs = saveStartMs;
  if (openPending) {
    openPending = false;
    current.kind = Kind::Open;
    current.inputMs = openMs;
    ring->push(current);
    if (!openAfterWake) return;
    current.kind = Kind::Wake;
    current.inputMs = 0;
  } else if (current.inputMs == 0) {
    return;
  }
  ring->push(current);
}

void flush() {
  if (!ring || ring->size() == 0 || writeFailed) return;
  char head[sizeof(CSV_HEADER)] = "";
  Storage.readFileToBuffer(CSV_PATH, head, sizeof(head));
  HalFile file = Storage.open(CSV_PATH, O_WRONLY | O_CREAT | O_APPEND);
  if (file && rotateDue(file.fileSize(), repairAt, head)) {
    file.close();
    Storage.remove(OLD_CSV_PATH);
    Storage.rename(CSV_PATH, OLD_CSV_PATH);
    file = Storage.open(CSV_PATH, O_WRONLY | O_CREAT | O_APPEND);
  }
  const size_t repairBefore = repairAt;
  const bool written = file && appendRows(file, *ring, repairAt);
  if (!(file && file.close() && written)) {
    // A fragment that a retry still cannot cut off goes with its file; the next flush starts fresh.
    if (repairBefore != NO_REPAIR && repairAt != NO_REPAIR && Storage.remove(CSV_PATH)) repairAt = NO_REPAIR;
    writeFailed = true;
    LOG_ERR("PERF", "Cannot write %s; %u rows kept", CSV_PATH, static_cast<unsigned>(ring->size()));
  }
}

}  // namespace perftrace
