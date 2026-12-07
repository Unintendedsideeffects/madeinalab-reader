#pragma once

#include <memory>

#include "network/KOReaderRecovery.h"

class Activity;
class GfxRenderer;
class MappedInputManager;

namespace features::koreader_sync {

void registerFeature();

std::unique_ptr<Activity> createRecoveryAuthActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     KOReaderRecovery::Record& record, bool matchingBoot);

}  // namespace features::koreader_sync
