#include "SetkaStyle.h"

#include <FreeInkUIGfxRenderer.h>

#include <algorithm>

#include "components/UIScale.h"
#include "components/UITheme.h"
#include "util/Experiments.h"

namespace setka {

namespace {
RefreshBudget screenBudget{kScreensPerHalf, kFastUpdatesPerHalf};  // render task, but for noteHeavyResidue()

HalDisplay::RefreshMode modeFor(const bool half) { return half ? HalDisplay::HALF_REFRESH : kUpdateRefresh; }

void applyExperiments() {
#ifdef SOVA_EXPERIMENTS
  const bool relaxed = experiments::on(experiments::RelaxedCadence);
  screenBudget.setLimits(relaxed ? experiments::kRelaxedScreensPerHalf : kScreensPerHalf,
                         relaxed ? experiments::kRelaxedUpdatesPerHalf : kFastUpdatesPerHalf);
#endif
}
}  // namespace

void noteHeavyResidue() { screenBudget.noteResidue(); }
void clearHeavyResidue() { screenBudget.clearResidue(); }

HalDisplay::RefreshMode ScreenCadence::entry() {
  applyExperiments();
  return modeFor(screenBudget.screenChange());
}

HalDisplay::RefreshMode ScreenCadence::update() {
  applyExperiments();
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
