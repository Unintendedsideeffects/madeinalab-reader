#pragma once

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"

class ReadingStatsExtendedActivity final : public Activity {
  ButtonNavigator buttonNavigator;
  int pageIndex = 0;  // 0 = Summary & 14-day chart, 1 = 8-week heatmap, 2 = Top books

 public:
  explicit ReadingStatsExtendedActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("ReadingStatsExtended", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};
