#pragma once

#include <cstddef>

// Host stub: counts live blocks and can fail the next allocations.
void* fiFontMalloc(size_t size);
void fiFontFree(void* ptr);

namespace fontalloc {
extern int liveBlocks;
extern int failNext;
}  // namespace fontalloc
