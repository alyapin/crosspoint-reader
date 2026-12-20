#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

enum class ChunkedRead : uint8_t { Done, Stopped, Failed };

// Reads `len` bytes from the file's current position into `bytes`, in `chunk`-sized reads, asking
// `stop` before each. On Stopped or Failed the buffer is released, so a caller can retry later.
template <typename File, typename Bytes, typename Stop>
ChunkedRead readChunked(File& file, const size_t len, const size_t chunk, Bytes& bytes, Stop&& stop) {
  bytes.resize(len);
  for (size_t off = 0; off < len; off += chunk) {
    const size_t n = std::min(chunk, len - off);
    const bool stopped = stop();
    if (stopped || static_cast<size_t>(file.read(bytes.data() + off, n)) != n) {
      Bytes().swap(bytes);
      return stopped ? ChunkedRead::Stopped : ChunkedRead::Failed;
    }
  }
  return ChunkedRead::Done;
}
