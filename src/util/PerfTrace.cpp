#include "PerfTrace.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

namespace perftrace {
namespace {
constexpr const char* FLAG_PATH = "/.crosspoint/perf.on";
constexpr const char* CSV_PATH = "/.crosspoint/perf.csv";
constexpr const char* OLD_CSV_PATH = "/.crosspoint/perf.old.csv";
constexpr size_t MAX_CSV_BYTES = 256 * 1024;
constexpr size_t RING_ROWS = 32;

// Allocated the first time tracing is on, then kept until reboot.
std::unique_ptr<Ring<RING_ROWS>> ring;
bool openPending = false;
bool openAfterWake = false;
bool wakePending = false;
uint32_t openMs = 0;
}  // namespace

bool enabled = false;
Row current;
uint32_t pendingInputMs = 0;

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
  current.inputMs = pendingInputMs;
  pendingInputMs = 0;
  current.startMs = millis();
#ifndef SIMULATOR
  current.mhz = getCpuFrequencyMhz();
#endif
}

// Only page renders reach here; one with no press behind it (an overlay closing) is not a turn.
void endRender(const uint32_t saveStartMs) {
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
  if (!ring || ring->size() == 0) return;
  HalFile file = Storage.open(CSV_PATH, O_WRONLY | O_CREAT | O_APPEND);
  if (file && file.fileSize() >= MAX_CSV_BYTES) {
    file.close();
    Storage.remove(OLD_CSV_PATH);
    Storage.rename(CSV_PATH, OLD_CSV_PATH);
    file = Storage.open(CSV_PATH, O_WRONLY | O_CREAT | O_APPEND);
  }
  if (!file) LOG_ERR("PERF", "Cannot open %s; rows dropped", CSV_PATH);
  if (file && file.fileSize() == 0) file.write(CSV_HEADER, sizeof(CSV_HEADER) - 1);
  char line[160];
  Row row;
  while (ring->pop(row)) {
    const size_t n = formatRow(line, sizeof(line), row);
    if (file) file.write(line, n);
  }
  if (file) file.close();
}

}  // namespace perftrace
