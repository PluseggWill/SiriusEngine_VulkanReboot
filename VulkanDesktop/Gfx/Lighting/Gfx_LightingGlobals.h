#pragma once

#include "Gfx_LightingMath.h"

#include "../../RenderContract/Gpu_LightingGlobals.h"

#include <glm/glm.hpp>

#include <algorithm>

using Gfx_LightingSettings = Gpu_LightingSettings;

// Gfx layer owns directional-shadow compare policy (sun direction + runtime toggles); RenderContract remains dependency-free.
inline Gpu_LightingGlobals Gfx_BuildLightingGlobals( const Gfx_LightingSettings& aSettings, const glm::mat4& aLightViewProj, float aPrefilterMaxMipLevel,
                                                     const glm::vec3& aSunDirectionTowardLight, uint32_t aShadowMapSize ) {
    const bool enableShadowCompare = Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aSettings.myShadowsEnabled, aSunDirectionTowardLight );
    return Gpu_BuildLightingGlobals( aSettings, aLightViewProj, aPrefilterMaxMipLevel, enableShadowCompare, aShadowMapSize );
}

inline Gpu_LightingGlobals Gfx_BuildLightingGlobals( const Gfx_LightingSettings& aSettings, const Gfx_LightingMath::Gfx_CascadedShadowSetup& aShadowSetup,
                                                     float aPrefilterMaxMipLevel, const glm::vec3& aSunDirectionTowardLight, uint32_t aShadowAtlasSize ) {
    const bool          enableShadowCompare = Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aSettings.myShadowsEnabled, aSunDirectionTowardLight );
    Gpu_LightingGlobals globals =
        Gpu_BuildLightingGlobals( aSettings, aShadowSetup.myCascades[ 0 ].myLightViewProj, aPrefilterMaxMipLevel, enableShadowCompare, aShadowAtlasSize );
    const uint32_t cascadeCount  = std::min( aShadowSetup.myCascadeCount, kGpuMaxShadowCascades );
    globals.myShadowParams.w     = static_cast< float >( std::max( 1u, cascadeCount ) );
    globals.myShadowExtra.x      = aShadowAtlasSize > 0u ? 1.0f / static_cast< float >( aShadowAtlasSize ) : 0.0f;
    globals.myShadowExtra.y      = std::clamp( aSettings.myShadowNormalBiasTexels, 0.0f, 4.0f );
    globals.myShadowExtra.z      = std::clamp( aSettings.myShadowCascadeFadeFraction, 0.0f, 0.25f );
    globals.myShadowViewWorldPos = glm::vec4( aShadowSetup.myViewWorldPos, 1.0f );
    globals.myShadowViewForward  = glm::vec4( aShadowSetup.myViewForward, 0.0f );
    for ( uint32_t i = 0; i < cascadeCount; ++i ) {
        globals.myLightViewProj[ i ]           = aShadowSetup.myCascades[ i ].myLightViewProj;
        globals.myCascadeSplits[ i ]           = aShadowSetup.mySplitDistances[ i ];
        globals.myCascadeTexelSize[ i ]        = aShadowSetup.myCascades[ i ].myWorldTexelSize;
        globals.myCascadeAtlasScaleOffset[ i ] = aShadowSetup.myAtlasScaleOffset[ i ];
    }
    return globals;
}
