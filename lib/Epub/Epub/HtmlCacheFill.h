#pragma once

#include <HalStorage.h>
#include <Logging.h>

#include <cstddef>
#include <cstdint>
#include <string>

// Passes a stream through until stop() asks to end it; the short write then ends a ZIP stream read with
// allowEarlyStop. A short write of `out` itself is kept apart, since that stream reports it as success too.
class StoppableSink final : public Print {
 public:
  StoppableSink(Print& out, bool (*stop)()) : out(out), stop(stop) {}
  size_t write(const uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* data, const size_t size) override {
    stopped = stopped || (stop && stop());
    if (stopped) return 0;
    const size_t written = out.write(data, size);
    failed = failed || written != size;
    return written;
  }
  bool stopped = false;
  bool failed = false;

 private:
  Print& out;
  bool (*stop)();
};

// Where a spine's unzipped HTML ended up.
enum class HtmlFill : uint8_t {
  Cached,   // complete at htmlPath
  InTemp,   // complete at tmpPath: the rename failed
  Stopped,  // stopNow() asked to stop; nothing left behind
  Failed,   // every attempt failed; nothing left behind
};

// Streams a spine's HTML into tmpPath and renames it to htmlPath once whole, so htmlPath never holds part of a
// chapter. stream(Print&) writes the HTML and returns its success; stopNow, when given, is asked between chunks.
// A failed attempt is retried (SD card timing), a stop is not.
template <typename File, typename Fs, typename Stream, typename Pause>
HtmlFill fillHtmlCache(Fs& fs, const std::string& tmpPath, const std::string& htmlPath, Stream&& stream,
                       bool (*stopNow)(), Pause&& pause) {
  bool streamed = false;
  bool stopped = false;
  uint32_t fileSize = 0;
  for (int attempt = 0; attempt < 3 && !streamed && !stopped; attempt++) {
    if (attempt > 0) {
      LOG_DBG("SCT", "Retrying stream (attempt %d)...", attempt + 1);
      pause(50);  // Brief delay before retry
    }

    // Remove any incomplete file from previous attempt before retrying
    if (fs.exists(tmpPath.c_str())) {
      fs.remove(tmpPath.c_str());
    }

    File tmpHtml;
    if (!fs.openFileForWrite("SCT", tmpPath, tmpHtml)) {
      continue;
    }
    StoppableSink sink(tmpHtml, stopNow);
    streamed = stream(sink) && !sink.stopped && !sink.failed;
    stopped = sink.stopped;
    fileSize = tmpHtml.size();
    // Explicitly close() file before calling remove()
    tmpHtml.close();

    // If streaming failed, remove the incomplete file immediately
    if (!streamed && fs.exists(tmpPath.c_str())) {
      fs.remove(tmpPath.c_str());
      LOG_DBG("SCT", "Removed incomplete temp file after failed attempt");
    }
  }

  if (stopped) {
    LOG_DBG("SCT", "HTML extraction stopped for input");
    return HtmlFill::Stopped;
  }
  if (!streamed) {
    LOG_ERR("SCT", "Failed to stream item contents to temp file after retries");
    return HtmlFill::Failed;
  }

  LOG_DBG("SCT", "Streamed temp HTML to %s (%d bytes)", tmpPath.c_str(), static_cast<int>(fileSize));

  // Promote to the persistent HTML cache immediately -- the inflate is complete and the bytes are
  // valid regardless of whether the layout build finishes, so reopening (even a window-only spine
  // that never finalizes its .bin) skips re-inflation. If the rename fails we just parse the temp.
  if (fs.rename(tmpPath.c_str(), htmlPath.c_str())) return HtmlFill::Cached;
  LOG_DBG("SCT", "Failed to promote HTML cache; parsing from temp");
  return HtmlFill::InTemp;
}
