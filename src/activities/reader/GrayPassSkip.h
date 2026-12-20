#pragma once

#include "PageTurnQueue.h"

// An anti-aliased page drops its gray pass while another turn is queued: the next page normally replaces
// it at once, so only the last page of a burst keeps its grays. Only on a plain B/W base whose baseline
// the cleanup rebuilds; a dedicated grayscale base waveform keeps its pass.
inline bool skipGrayPassForQueuedTurn(const bool skippableBase, const PageTurnQueue& turns) {
  return skippableBase && turns.pending();
}

// The UC8179's B/W base blocks until its waveform is over and leaves both RAM planes on the page, so its
// text pages skip too; the cleanup finds the baseline already in sync.
inline bool grayPassSkippableBase(const bool asyncBwBase, const bool uc8179, const bool pageHasImages) {
  return asyncBwBase || (uc8179 && !pageHasImages);
}

// The queued turn never came (an opposite press cancelled it, or a menu cleared the queue): once the
// reader is idle, the page is drawn again for its grays.
inline bool repaintSkippedGrays(const bool skipped, const PageTurnQueue& turns, const bool turnGuardActive,
                                const bool overlayOpen) {
  return skipped && !turns.pending() && !turnGuardActive && !overlayOpen;
}
