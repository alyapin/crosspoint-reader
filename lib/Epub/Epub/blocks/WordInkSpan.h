#pragma once

#include <cstdint>

// Horizontal reach of word i on a laid-out line, from word positions alone, so a tiled grayscale band can
// skip a word without walking its glyphs. Requires xpos in ascending (visual left-to-right) order: the
// word's ink then starts at xpos[i] and ends at the next word that starts further right, each widened by
// pad (glyph bearings and overhang, negative kerning or tracking before the next word). The rightmost word
// has no such neighbour, so its right side stays open.
struct WordInkSpan {
  static constexpr int OPEN_RIGHT = INT16_MAX * 2;
  int left;
  int right;
};

inline WordInkSpan wordInkSpan(const int16_t* xpos, const uint16_t count, const uint16_t i, const int pad) {
  for (uint16_t j = i + 1; j < count; ++j) {
    if (xpos[j] > xpos[i]) return {xpos[i] - pad, xpos[j] + pad};
  }
  return {xpos[i] - pad, WordInkSpan::OPEN_RIGHT};
}
