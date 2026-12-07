#include "features/reading_stats_extended/Registration.h"

#include <FeatureFlags.h>

#include <new>

#include "SettingInfo.h"
#include "core/features/FeatureCatalog.h"
#include "core/registries/SettingsActionRegistry.h"

#if ENABLE_READING_STATS && ENABLE_READING_STATS_EXTENDED
#include "activities/apps/ReadingStatsExtendedActivity.h"
#endif

namespace features::reading_stats_extended {
namespace {

#if ENABLE_READING_STATS && ENABLE_READING_STATS_EXTENDED
bool isSettingsActionSupported() {
  return core::FeatureCatalog::isEnabled("reading_stats") && core::FeatureCatalog::isEnabled("reading_stats_extended");
}

Activity* createSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, void* callbackCtx,
                                 void (*onComplete)(void* ctx), void (*onCompleteBool)(void* ctx, bool result)) {
  (void)callbackCtx;
  (void)onComplete;
  (void)onCompleteBool;
  return new (std::nothrow) ReadingStatsExtendedActivity(renderer, mappedInput);
}
#endif

}  // namespace

void registerFeature() {
#if ENABLE_READING_STATS && ENABLE_READING_STATS_EXTENDED
  core::SettingsActionEntry settingsEntry{};
  settingsEntry.action = SettingAction::ReadingStatsExtended;
  settingsEntry.isSupported = isSettingsActionSupported;
  settingsEntry.create = createSettingsActivity;
  core::SettingsActionRegistry::add(settingsEntry);
#endif
}

}  // namespace features::reading_stats_extended
