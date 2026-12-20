#pragma once
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <ScanwordClueLayout.h>

#include <algorithm>

#include "RefreshBudget.h"
#include "fontIds.h"

// Tokens of the "Setka" UI style (.claude/skills/ui-style/SKILL.md) for the
// screens this fork adds. Text uses the UI font roles (Unbounded on the X4 Pro,
// Ubuntu elsewhere); the hero digit and Golos faces are compiled into X4 Pro
// builds only, and other boards map them onto the Ubuntu UI faces so shared
// code still builds there.
namespace setka {

constexpr int kText10Font = UI_10_FONT_ID;
constexpr int kText12Font = UI_12_FONT_ID;
#if SOVA_UNBOUNDED_UI
constexpr int kDenseFont = GOLOS_8_FONT_ID;             // narrow face for dense game text (scanword clue cells)
constexpr int kHeroFont = UNBOUNDED_61_FONT_ID;         // ~96 px digits: the screen's one big number
constexpr int kHeroSmallFont = UNBOUNDED_31_FONT_ID;    // ~48 px digits: a secondary number
constexpr int kDigitsFont = UNBOUNDED_19_FONT_ID;       // ~30 px digits: numbers under covers
constexpr int kDigitsSmallFont = UNBOUNDED_14_FONT_ID;  // ~22 px digits
constexpr int kDigitsMiniFont = UNBOUNDED_11_FONT_ID;   // ~17 px digits: the level in the brightness overlay
#else
constexpr int kDenseFont = SMALL_FONT_ID;
constexpr int kHeroFont = UI_12_FONT_ID;
constexpr int kHeroSmallFont = UI_12_FONT_ID;
constexpr int kDigitsFont = UI_12_FONT_ID;
constexpr int kDigitsSmallFont = UI_10_FONT_ID;
constexpr int kDigitsMiniFont = UI_10_FONT_ID;
#endif
constexpr int kCaptionFont = SMALL_FONT_ID;
// The X4 Pro text faces carry SemiBold in the family's bold slot.
constexpr EpdFontFamily::Style kSemiBold = EpdFontFamily::BOLD;

constexpr int kSelectionBarWidth = 10;  // left bar on the selected list row or tab
constexpr int kCellFrameWidth = 4;      // inset frame on the selected grid cell
constexpr int kRuleWidth = 2;           // black rule between sections
constexpr int kTabUnderline = 2;         // under the active tab while a list row has the focus
constexpr int kSidePadding = 20;
// The selection bar sits in the side padding, clear of the X4 Pro bezel; list
// text starts past it, so a label does not shift when the selection moves.
constexpr int kSelectionBarX = kSidePadding - kSelectionBarWidth;
constexpr int kRowTextX = kSidePadding + 12;
// Captions above the button hints: the last line's baseline sits this far
// above the hint band, the safe area's bottom (14 px over the X4 hint frames).
constexpr int kHintCaptionGap = 11;
constexpr int kProgressHeight = 12;
constexpr int kMinTouch = 44;
// Row pitch, no gap between rows: a navigation row (icon + label) and a
// label + value row (settings).
constexpr int kNavRowHeight = 64;
constexpr int kListRowHeight = 56;
// Rows the screens draw themselves. The X4 takes the stock lists' geometry
// inside its bezel: bar at 13, a label or an icon at 35 (an icon's label at 69),
// 56 px rows in the settings face, values ending 23 px from the right edge.
// Stock label + subtitle rows keep that 24 px icon there (32 px elsewhere).
#if FREEINK_DEVICE_X4
constexpr int kListBarX = 13;
constexpr int kListTextX = 35;
constexpr int kListIconX = 35;
constexpr int kListIconGap = 10;
constexpr int kListValueInset = 23;
constexpr int kListPitch = kListRowHeight;
constexpr int kListFont = kText10Font;
constexpr int kSubtitleRowIcon = 24;
#else
constexpr int kListBarX = kSelectionBarX;
constexpr int kListTextX = kRowTextX;
constexpr int kListIconX = kRowTextX;
constexpr int kListIconGap = 16;
constexpr int kListValueInset = kSidePadding;
constexpr int kListPitch = kNavRowHeight;
constexpr int kListFont = kText12Font;
constexpr int kSubtitleRowIcon = 32;
#endif
// Game boards: "‹ Выйти" and the game status under the status line, then the board.
constexpr int kGameTopLineY = 40;
constexpr int kGameBoardTop = 84;

// Long-lived screens: HALF on entry, FAST for in-screen updates, and one HALF
// after every kFastUpdatesPerHalf FAST updates to clear ghosting.
constexpr HalDisplay::RefreshMode kEntryRefresh = HalDisplay::HALF_REFRESH;
constexpr HalDisplay::RefreshMode kUpdateRefresh = HalDisplay::FAST_REFRESH;
constexpr int kFastUpdatesPerHalf = 20;

class RefreshCadence {
 public:
  HalDisplay::RefreshMode entry() {
    fastSinceHalf_ = 0;
    return kEntryRefresh;
  }
  HalDisplay::RefreshMode update() {
    if (fastSinceHalf_ >= kFastUpdatesPerHalf) return entry();
    ++fastSinceHalf_;
    return kUpdateRefresh;
  }

 private:
  int fastSinceHalf_ = 0;
};

// The OS screens (Home, its tabs and menus, shelves) enter FAST instead and share
// one RefreshBudget: a HALF every kScreensPerHalf screen changes, every
// kFastUpdatesPerHalf updates, and after a screen that leaves heavy residue.
// Six: one HALF per six changes refreshes for ~4.2 s (5 x 500 + 1720 ms) instead
// of ~10.3 s (6 x 1720 ms), and a typical trip (Home, a tab, a list, back) stays
// within them.
constexpr int kScreensPerHalf = 6;
// UC8179 ghosts less: a HALF every 12 screen changes and every 40 updates.
constexpr int kUc8179ScreensPerHalf = 12;
constexpr int kUc8179UpdatesPerHalf = 40;

class ScreenCadence {
 public:
  HalDisplay::RefreshMode entry();
  HalDisplay::RefreshMode update();
  // A repaint with a stated ghosting reason; restarts the budget.
  HalDisplay::RefreshMode half();
};

inline void drawSelectionBar(const GfxRenderer& renderer, const int x, const int y, const int height) {
  renderer.fillRect(x, y, kSelectionBarWidth, height, true);
}

inline void drawCellFrame(const GfxRenderer& renderer, const int x, const int y, const int width, const int height) {
  renderer.drawRect(x, y, width, height, kCellFrameWidth, true);
}

// Last move marker on a board square: 2 px dashes inset 2 px, one dash in each corner.
inline void drawDashedFrame(const GfxRenderer& renderer, const int x, const int y, const int size) {
  constexpr int kInset = 2;
  constexpr int kWidth = 2;
  constexpr int kDash = 8;
  constexpr int kGap = 4;
  const int length = size - 2 * kInset;
  const int left = x + kInset;
  const int top = y + kInset;
  for (int d = 0; d < length; d += kDash + kGap) {
    const int n = std::min(kDash, length - d);
    renderer.fillRect(left + d, top, n, kWidth, true);
    renderer.fillRect(left + d, top + length - kWidth, n, kWidth, true);
    renderer.fillRect(left, top + d, kWidth, n, true);
    renderer.fillRect(left + length - kWidth, top + d, kWidth, n, true);
  }
}

inline void drawRule(const GfxRenderer& renderer, const int x, const int y, const int width) {
  renderer.fillRect(x, y, width, kRuleWidth, true);
}

// The clock and battery line exactly as the Lyra header draws it (Light
// caption, battery glyph after the percent, same corners), for screens that
// draw their own top. Returns the y just below it.
int drawStatusLine(const GfxRenderer& renderer);

// A cover placeholder's title in caption lines: whole words, and a word wider
// than the line hyphenated by the scanword clue rules; an ellipsis past maxLines.
void captionLines(const GfxRenderer& renderer, const char* title, int width, uint8_t maxLines,
                  scanword::ClueLines& out);

// Black fill on a LightGray-dithered track inside a 1 px black outline.
inline void drawProgressBar(const GfxRenderer& renderer, const int x, const int y, const int width, int percent) {
  percent = std::clamp(percent, 0, 100);
  const int inner = width - 2;
  const int filled = inner * percent / 100;
  renderer.drawRect(x, y, width, kProgressHeight, true);
  renderer.fillRect(x + 1, y + 1, filled, kProgressHeight - 2, true);
  renderer.fillRectDither(x + 1 + filled, y + 1, inner - filled, kProgressHeight - 2, Color::LightGray);
}

// The same bar standing upright: it fills from the bottom.
inline void drawProgressBarVertical(const GfxRenderer& renderer, const int x, const int y, const int width,
                                    const int height, int percent) {
  percent = std::clamp(percent, 0, 100);
  const int inner = height - 2;
  const int filled = inner * percent / 100;
  renderer.drawRect(x, y, width, height, true);
  renderer.fillRect(x + 1, y + 1 + inner - filled, width - 2, filled, true);
  renderer.fillRectDither(x + 1, y + 1, width - 2, inner - filled, Color::LightGray);
}

// Lines `text` takes at `width`, at most maxLines. A text that fits one line
// is measured, not wrapped, so the common case allocates nothing.
inline int textLines(const GfxRenderer& renderer, const int fontId, const char* text, const int width,
                     const int maxLines) {
  if (renderer.getTextWidth(fontId, text) <= width) return 1;
  return static_cast<int>(renderer.wrappedText(fontId, text, width, maxLines).size());
}

// Draws `text` from (x, y) in whole words on up to maxLines lines, wrapping
// only when it does not fit one; returns the y under it.
inline int drawTextLines(const GfxRenderer& renderer, const int fontId, const int x, int y, const char* text,
                         const int width, const int maxLines) {
  const int line = renderer.getLineHeight(fontId);
  if (renderer.getTextWidth(fontId, text) <= width) {
    renderer.drawText(fontId, x, y, text);
    return y + line;
  }
  for (const auto& part : renderer.wrappedText(fontId, text, width, maxLines)) {
    renderer.drawText(fontId, x, y, part.c_str());
    y += line;
  }
  return y;
}

// Top of the last caption line above the hint band that starts at hintsTop.
inline int hintCaptionTop(const GfxRenderer& renderer, const int fontId, const int hintsTop) {
  return hintsTop - kHintCaptionGap - renderer.getFontAscenderSize(fontId);
}

// Height of the hero digits above the baseline. Unbounded's line box carries
// a tall empty ascender, so lay hero numbers out by this, not getLineHeight().
inline int heroCapHeight(const GfxRenderer& renderer, const int fontId) {
  int32_t advance = 0;
  int top = 0;
  return renderer.getCodepointMetrics(fontId, '1', EpdFontFamily::REGULAR, advance, top)
             ? top
             : renderer.getFontAscenderSize(fontId);
}

// Draws a hero number with the top of its digits at capTopY; returns its width.
inline int drawHeroNumber(const GfxRenderer& renderer, const int fontId, const int x, const int capTopY,
                          const char* text) {
  renderer.drawText(fontId, x, capTopY + heroCapHeight(renderer, fontId) - renderer.getFontAscenderSize(fontId), text);
  return renderer.getTextWidth(fontId, text);
}

}  // namespace setka
