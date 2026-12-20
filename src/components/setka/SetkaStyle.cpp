#include "SetkaStyle.h"

#include <FreeInkUIGfxRenderer.h>

#include <algorithm>

#include "CrossPointSettings.h"
#include "components/UIScale.h"
#include "components/UITheme.h"

namespace setka {

namespace {
RefreshBudget screenBudget{kScreensPerHalf, kFastUpdatesPerHalf};  // render task, but for noteHeavyResidue()

HalDisplay::RefreshMode modeFor(const bool half) { return half ? HalDisplay::HALF_REFRESH : kUpdateRefresh; }

bool proUc8179() { return BoardConfig::isX4Pro() && display.getController() == HalDisplay::Controller::UC8179; }

// Per paint: the panel is probed at boot, after static initialization.
void applyPanelLimits() {
  if (proUc8179()) screenBudget.setLimits(kUc8179ScreensPerHalf, kUc8179UpdatesPerHalf);
}
}  // namespace

void noteHeavyResidue() { screenBudget.noteResidue(); }

void noteReaderPage() {
  if (proUc8179()) {
    screenBudget.clearResidue();
  } else {
    screenBudget.noteResidue();
  }
}

bool fastBookOpen() { return proUc8179() && SETTINGS.getRefreshFrequency() > 1; }

HalDisplay::RefreshMode ScreenCadence::entry() {
  applyPanelLimits();
  return modeFor(screenBudget.screenChange());
}

HalDisplay::RefreshMode ScreenCadence::update() {
  applyPanelLimits();
  return modeFor(screenBudget.update());
}

HalDisplay::RefreshMode ScreenCadence::half() { return modeFor(screenBudget.half()); }

int drawStatusLine(const GfxRenderer& renderer) {
  namespace fui = freeink::ui;
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  const auto spec = uiScaleSpec();
  fui::GfxRendererFrame<1> ui(renderer, spec.smallFontId, spec.bodyFontId, spec.titleFontId);
  ui.target.setFont(fui::GfxRendererTarget::FONT_SMALL, SMALL_FONT_ID);
  ui.target.setFont(fui::GfxRendererTarget::FONT_LABEL, SMALL_FONT_ID);
  fui::HeaderProps props;
  BaseTheme::applyHeaderStatus(renderer, props);
  props.styles = fui::plainStyles();  // no band fill over what the screen already drew
  const int strip = metrics.batteryBarHeight;
  // headerBand lowers the band's top by the board's header offset; keep the strip whole.
  const int height = strip + std::max(0, static_cast<int>(BoardConfig::ACTIVE.headerOffsetY));
  const fui::Rect band =
      BaseTheme::headerBand(renderer,
                            fui::Rect{0, static_cast<int16_t>(metrics.topPadding),
                                      static_cast<int16_t>(renderer.getScreenWidth()), static_cast<int16_t>(height)},
                            props);
  fui::header(ui.frame, band, props);
  return band.y + strip;
}

void captionLines(const GfxRenderer& renderer, const char* title, const int width, const uint8_t maxLines,
                  scanword::ClueLines& out) {
  const auto measure = [](void* ctx, const char* text) {
    return static_cast<const GfxRenderer*>(ctx)->getTextWidth(kCaptionFont, text);
  };
  scanword::layoutClue(title, width, maxLines, measure, const_cast<GfxRenderer*>(&renderer), out);
}

}  // namespace setka
