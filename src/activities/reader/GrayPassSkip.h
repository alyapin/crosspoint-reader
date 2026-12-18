#pragma once

#include "PageTurnQueue.h"

// An anti-aliased page drops its gray pass while another turn is queued: the next page replaces it at
// once, so only the last page of a burst keeps its grays. Only on the async B/W base, a plain refresh
// whose baseline the cleanup rebuilds; a dedicated grayscale base waveform keeps its pass.
inline bool skipGrayPassForQueuedTurn(const bool asyncBwBase, const PageTurnQueue& turns) {
  return asyncBwBase && turns.pending();
}
