#pragma once

#include "Gfx_LightingMath.h"

#include "../../RenderContract/Gpu_LightingGlobals.h"

#include <glm/glm.hpp>

using Gfx_LightingSettings = Gpu_LightingSettings;

inline Gpu_LightingGlobals Gfx_BuildLightingGlobals( const Gfx_LightingSettings& aSettings, const std::array< glm::mat4, 4 >& aLightViewProj, const glm::vec4& aCascadeSplits,
                                                     float aPrefilterMaxMipLevel, const glm::vec3& aSunDirectionTowardLight, uint32_t aShadowMapSize ) {
    const bool enableShadowCompare = Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aSettings.myShadowsEnabled, aSunDirectionTowardLight );
    return Gpu_BuildLightingGlobals( aSettings, aLightViewProj, aCascadeSplits, aPrefilterMaxMipLevel, enableShadowCompare, aShadowMapSize );
}
