#pragma once

#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/PostEffect/Gfx_AoSettings.h"
#include "../RenderContract/Gpu_EnvironmentData.h"

class Gfx_RenderCamera;

namespace UtilLightingPanel {
// Parent window/tab must already be open (no Begin/End here).
void BuildSunContents( Gpu_EnvironmentData& anEnvironment, bool& aShowSunGizmo );
void BuildShadowContents( Gfx_LightingSettings& aLightingSettings );
void BuildShadowIblContents( Gfx_LightingSettings& aLightingSettings );
void BuildDdgiContents( Gfx_LightingSettings& aLightingSettings, const Gfx_RenderCamera& aCamera, bool& aShowVolumeBounds );
void BuildAoContents( Gfx_AoSettings& aAoSettings );
void BuildContactSoftContents( Gfx_AoSettings& aAoSettings );

// Foreground overlay: world-space sun ray + view-relative HUD compass (call after ImGui::NewFrame panels).
void DrawViewportSunGizmo( const Gpu_EnvironmentData& anEnvironment, const Gfx_LightingSettings& aLightingSettings, const Gfx_RenderCamera& aCamera, bool aShowSunGizmo,
                           bool aShowDdgiVolumeBounds );
}  // namespace UtilLightingPanel
