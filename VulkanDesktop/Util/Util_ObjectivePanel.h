#pragma once

#include "../Gfx/Scene/Gfx_ObjectiveRuntime.h"
#include "../Gfx/Scene/Gfx_SceneDesc.h"

namespace UtilObjectivePanel {

// Floating HUD overlay (owns Begin/End). No-op when objective is None or aShowHud is false.
void DrawHud( const Gfx_SceneObjectiveDesc& aObjective, const Gfx_ObjectiveRuntimeState& aState, bool aShowHud );

}  // namespace UtilObjectivePanel
