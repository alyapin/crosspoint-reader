#ifdef SOVA_EXPERIMENTS

#include "ExperimentsActivity.h"

#include "CrossPointSettings.h"
#include "components/UITheme.h"
#include "util/Experiments.h"

namespace fui = freeink::ui;

namespace {
struct Row {
  StrId label;
  experiments::Toggle toggle;
};

constexpr Row ROWS[] = {
    {StrId::STR_EXP_HOME_WITHOUT_HALF, experiments::HomeWithoutHalf},
    {StrId::STR_EXP_FAST_BOOK_OPEN, experiments::FastBookOpen},
    {StrId::STR_EXP_FAST_WAKE, experiments::FastWake},
    {StrId::STR_EXP_RELAXED_CADENCE, experiments::RelaxedCadence},
};
}  // namespace

void ExperimentsActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  SETTINGS.experiments ^= ROWS[index].toggle;
  SETTINGS.saveToFile();
  requestUpdate();
}

void ExperimentsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  for (int i = 0; i < listCount(); ++i) {
    rows[i].label = I18N.get(ROWS[i].label);
    rows[i].actionValue = static_cast<int16_t>(i);
    GUI.setCheckboxRow(rows[i], (SETTINGS.experiments & ROWS[i].toggle) != 0);
  }
  fui::ListProps props;
  props.items = rows;
  props.count = listCount();
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.valueInset = 8;
  props.labelText = screen.theme().smallText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}

#endif
