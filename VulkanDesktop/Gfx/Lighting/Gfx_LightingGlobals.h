#pragma once

#include "Gfx_LightingMath.h"

#include "../../RenderContract/Gpu_LightingGlobals.h"

#include <glm/glm.hpp>

using Gfx_LightingSettings = Gpu_LightingSettings;

inline Gpu_LightingGlobals Gfx_BuildLightingGlobals( const Gfx_LightingSettings& aSettings, const std::array< glm::mat4, kGpuMaxShadowCascades >& aLightViewProj,
                                                     const glm::vec4& aCascadeSplits, float aPrefilterMaxMipLevel, const glm::vec3& aSunDirectionTowardLight,
                                                     uint32_t aShadowMapSize ) {
    const bool enableShadowCompare = Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aSettings.myShadowsEnabled, aSunDirectionTowardLight );
    return Gpu_BuildLightingGlobals( aSettings, aLightViewProj, aCascadeSplits, aPrefilterMaxMipLevel, enableShadowCompare, aShadowMapSize );
}

inline Gpu_LightingGlobals Gfx_BuildLightingGlobals( const Gfx_LightingSettings& aSettings, const Gfx_LightingMath::Gfx_CsmSetup& aShadowSetup, float aPrefilterMaxMipLevel,
                                                     const glm::vec3& aSunDirectionTowardLight ) {
    Gpu_LightingGlobals globals = Gfx_BuildLightingGlobals( aSettings, aShadowSetup.myLightViewProj, aShadowSetup.myCascadeSplits, aPrefilterMaxMipLevel,
                                                            aSunDirectionTowardLight, aShadowSetup.myMapSize );
    globals.myShadowExtra.x     = aShadowSetup.myFarPlane;
    globals.myShadowExtra.z     = aShadowSetup.myCascadeFadeFraction;
    globals.myShadowExtra.w     = aShadowSetup.myNearPlane;
    globals.myShadowViewDepth   = aShadowSetup.myShadowViewDepth;
    for ( uint32_t i = 0; i < kGpuMaxShadowCascades; ++i ) {
        globals.myCascadeTexelSize[ i ] = aShadowSetup.myCascades[ i ].myWorldTexelSize;
    }
    return globals;
}
