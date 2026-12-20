#pragma once

#ifdef SOVA_EXPERIMENTS

#include "activities/UiListActivity.h"

// Settings > System > Experiments: on/off rows for the experiments::Toggle bits.
class ExperimentsActivity final : public UiListActivity {
 public:
  ExperimentsActivity(GfxRenderer& renderer, MappedInputManager& input)
      : UiListActivity("Experiments", renderer, input) {}

 private:
  static constexpr int ROW_COUNT = 1;

  freeink::ui::ListItem rows[ROW_COUNT]{};

  int listCount() const override { return ROW_COUNT; }
  const char* headerTitle() const override { return tr(STR_EXPERIMENTS); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
};

#endif
