#pragma once

#include "Util_EngineConfig.h"

#include <cstdint>

namespace UtilPerfLog {

// Append a completed frame at the next platform frame start (last shutdown frame has no sample).
// schemaVersion 2 adds CPU wall-clock breakdown; these values are not GPU timestamp durations.
void AppendFrame( const Util_EngineConfig& aConfig, uint64_t aFrameIndex, float aFrameMs, uint32_t aDrawCalls, uint32_t aVisibleDraws, uint32_t aActiveViews,
                  const char* aMaterialPath, float aWorkMs, float aPresentWaitMs, float aFenceWaitMs, uint32_t aShadowDrawCalls, float aShadowRecordMs );

}  // namespace UtilPerfLog
