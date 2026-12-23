#pragma once

#include "../Culling/Gfx_Bounds.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace Gfx_LightingMath {

// Directional shadow ortho: Vulkan clip Z [0,1] via glm::orthoRH_ZO (not OpenGL [-1,1] ortho).
// Reverse-Z: pass (far, near) as ZO near/far args so near objects map to ~1.0 in the depth buffer.

struct Gfx_KhronosShadowOrtho {
    float myLeft   = -1.0f;
    float myRight  = 1.0f;
    float myBottom = -1.0f;
    float myTop    = 1.0f;
    float myNear   = 0.1f;  // positive distance to near clip plane in light view
    float myFar    = 100.0f;
};

struct Gfx_DirectionalShadowSetup {
    glm::mat4 myLightViewProj{ 1.0f };
    float     myLightSpaceDepthRange = 1.0f;
    float     myDepthBiasConstant    = 0.0f;  // scaled depthBiasConstantFactor for vkCmdSetDepthBias
    float     myDepthBiasSlope       = 0.0f;  // scaled depthBiasSlopeFactor for vkCmdSetDepthBias
    float     myOrthoWidth           = 0.0f;
    float     myOrthoHeight          = 0.0f;
    float     myWorldTexelSize       = 0.0f;
};

constexpr uint32_t kGfxShadowCascadeCount = 4u;

struct Gfx_CsmSetup {
    std::array< glm::mat4, kGfxShadowCascadeCount >                  myLightViewProj{};
    std::array< Gfx_DirectionalShadowSetup, kGfxShadowCascadeCount > myCascades{};
    // xyz = far split distances along camera forward (world units); w = cascade count.
    // Must match Pbr_SelectCascadeIndex / Gpu_LightingGlobals::myCascadeSplits.
    glm::vec4 myCascadeSplits{ 0.0f, 0.0f, 0.0f, 1.0f };
    glm::vec4 myShadowViewDepth{ 0.0f, 0.0f, -1.0f, 0.0f };
    float     myNearPlane           = 0.1f;
    float     myFarPlane            = 256.0f;
    float     myCascadeFadeFraction = 0.04f;
    float     myDepthBiasConstant   = -1.4f;
    float     myDepthBiasSlope      = -1.7f;
    uint32_t  myMapSize             = 1024u;
};

struct Gfx_CsmParams {
    uint32_t myCascadeCount        = 2u;
    float    mySplitLambda         = 0.65f;
    float    myNearPlane           = 0.1f;
    float    myFarPlane            = 256.0f;
    float    myAspect              = 16.0f / 9.0f;
    float    myFovDegrees          = 60.0f;
    float    myCascadeFadeFraction = 0.04f;
};

struct Gfx_LightSpaceBounds {
    glm::vec3 myMin{ std::numeric_limits< float >::max() };
    glm::vec3 myMax{ std::numeric_limits< float >::lowest() };
};

// Default sun for Z-up outdoor scenes (surface → sun): high noon with slight +X/+Y bias.
inline glm::vec3 Gfx_DefaultSunDirectionTowardLight() {
    return glm::normalize( glm::vec3( 0.1f, 0.2f, 1.0f ) );
}

// Z-up v0 directional shadow map is fit for overhead sun only (Khronos outdoor contract).
inline bool Gfx_IsSunElevationValidForShadows( const glm::vec3& aSunDirectionTowardLight ) {
    constexpr float kMinSunUpDot = 0.08f;  // reject below-horizon / grazing (surface→sun must have +Z)
    return aSunDirectionTowardLight.z > kMinSunUpDot;
}

inline bool Gfx_ShouldCompareDirectionalShadows( bool aShadowsEnabled, const glm::vec3& aSunDirectionTowardLight ) {
    return aShadowsEnabled && Gfx_IsSunElevationValidForShadows( aSunDirectionTowardLight );
}

// Clip-convention contract for the Vulkan viewport/depth model, not a backend API dependency.
inline glm::mat4 Gfx_VulkanStyleProjection( glm::mat4 aProjection ) {
    // Negate clip Y, including off-center orthographic translation (not only the scale).
    for ( int column = 0; column < 4; ++column ) {
        aProjection[ column ][ 1 ] *= -1.0f;
    }
    return aProjection;
}

// Vulkan viewport depth from clip Z after perspective divide (spec: z_fb = z_ndc*(max-min)+min).
inline float Gfx_ClipZToFramebufferDepth( float aClipZ, float aMinDepth = 0.0f, float aMaxDepth = 1.0f ) {
    return aClipZ * ( aMaxDepth - aMinDepth ) + aMinDepth;
}

// Shadow compare ref must match what the shadow pass wrote (ZO clip + [0,1] viewport ⇒ identity).
inline float Gfx_MapClipZToShadowCompareDepth( float aClipZ ) {
    return Gfx_ClipZToFramebufferDepth( aClipZ );
}

// Directional reverse-Z ortho: nearDist/farDist are positive eye distances (nearDist < farDist).
// ZO near/far args are swapped so near → clipZ≈1, far → clipZ≈0.
// Clip-convention contract for the Vulkan viewport/depth model, not a backend API dependency.
inline glm::mat4 Gfx_MakeVulkanOrthoReverseZ( float aLeft, float aRight, float aBottom, float aTop, float aNearDist, float aFarDist ) {
    return Gfx_VulkanStyleProjection( glm::orthoRH_ZO( aLeft, aRight, aBottom, aTop, aFarDist, aNearDist ) );
}

inline float Gfx_ComputeDirectionalLightReach( const Gfx_Bounds& aSceneBounds ) {
    const glm::vec3 extent    = aSceneBounds.myMax - aSceneBounds.myMin;
    const float     maxExtent = std::max( extent.x, std::max( extent.y, extent.z ) );
    return std::max( maxExtent * 2.5f, 16.0f );
}

inline glm::mat4 Gfx_ComputeDirectionalLightView( const glm::vec3& aSunDirectionTowardLight, const glm::vec3& aFocusCenter, float aSceneReach ) {
    // aSunDirectionTowardLight = surface → sun (same as cluster / Pbr_EvalDirect L).
    // Shadow pass must look along incoming light (-sunDir), so place the eye on the sun side of the focus.
    const glm::vec3 lightDir = glm::normalize( aSunDirectionTowardLight );

    glm::vec3 up = glm::vec3( 0.0f, 0.0f, 1.0f );
    // Z-up outdoor sun is often near +Z; avoid lookAt degeneracy when up ≈ view (-sunDir).
    if ( std::abs( glm::dot( up, lightDir ) ) >= 0.85f ) {
        up = glm::vec3( 0.0f, 1.0f, 0.0f );
    }

    const glm::vec3 lightPosition = aFocusCenter + lightDir * aSceneReach;
    return glm::lookAt( lightPosition, aFocusCenter, up );
}

inline float Gfx_ComputeShadowOrthoPadding( const Gfx_Bounds& aSceneBounds ) {
    const glm::vec3 extent    = aSceneBounds.myMax - aSceneBounds.myMin;
    const float     maxExtent = std::max( extent.x, std::max( extent.y, extent.z ) );
    return std::max( 0.005f, maxExtent * 0.15f );  // was 0.08 — too tight; receivers near ortho edge sample border
}

inline void Gfx_ExpandLightSpaceBounds( Gfx_LightSpaceBounds& aBounds, const glm::mat4& aLightView, const glm::vec3& aWorldPoint ) {
    const glm::vec3 lightSpace = glm::vec3( aLightView * glm::vec4( aWorldPoint, 1.0f ) );
    aBounds.myMin              = glm::min( aBounds.myMin, lightSpace );
    aBounds.myMax              = glm::max( aBounds.myMax, lightSpace );
}

inline glm::mat4 Gfx_ComputeKhronosShadowMatrix( const glm::mat4& aLightView, const Gfx_KhronosShadowOrtho& aOrtho ) {
    return Gfx_MakeVulkanOrthoReverseZ( aOrtho.myLeft, aOrtho.myRight, aOrtho.myBottom, aOrtho.myTop, aOrtho.myNear, aOrtho.myFar ) * aLightView;
}

inline float Gfx_ComputeShadowDepthBiasConstant( float /*aLightSpaceDepthRange*/ ) {
    // Khronos shadow subpass uses fixed depth-buffer bias (-1.4, -1.7), not scaled by world ortho extent.
    constexpr float kKhronosDepthBiasConstant = -1.4f;
    return kKhronosDepthBiasConstant;
}

inline float Gfx_ComputeShadowWorldTexelSize( float aOrthoWidth, float aOrthoHeight, uint32_t aShadowMapSize ) {
    return aShadowMapSize > 0u ? std::max( aOrthoWidth, aOrthoHeight ) / static_cast< float >( aShadowMapSize ) : 0.0f;
}

// Snap ortho XY to shadow-map texels so the matrix stays stable when the fly camera moves.
inline void Gfx_SnapKhronosShadowOrthoToTexels( Gfx_KhronosShadowOrtho& aOrtho, const glm::mat4& aLightView, const glm::vec3& aSnapFocusWorld, uint32_t aShadowMapSize ) {
    if ( aShadowMapSize == 0 ) {
        return;
    }

    const float orthoWidth  = aOrtho.myRight - aOrtho.myLeft;
    const float orthoHeight = aOrtho.myTop - aOrtho.myBottom;
    if ( orthoWidth <= 0.0f || orthoHeight <= 0.0f ) {
        return;
    }

    const float texelX = orthoWidth / static_cast< float >( aShadowMapSize );
    const float texelY = orthoHeight / static_cast< float >( aShadowMapSize );

    const glm::vec3 focusLight = glm::vec3( aLightView * glm::vec4( aSnapFocusWorld, 1.0f ) );
    const float     snappedX   = std::floor( focusLight.x / texelX ) * texelX;
    const float     snappedY   = std::floor( focusLight.y / texelY ) * texelY;
    const float     deltaX     = snappedX - focusLight.x;
    const float     deltaY     = snappedY - focusLight.y;

    aOrtho.myLeft += deltaX;
    aOrtho.myRight += deltaX;
    aOrtho.myBottom += deltaY;
    aOrtho.myTop += deltaY;
}

// Scene-only directional shadow fit (sun + opaque AABB). Independent of camera pose.
inline Gfx_DirectionalShadowSetup Gfx_ComputeKhronosDirectionalShadowSetup( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds,
                                                                            uint32_t aShadowMapSize ) {
    const glm::vec3 focusCenter = Gfx_BoundsCenter( aSceneBounds );
    const float     sceneReach  = Gfx_ComputeDirectionalLightReach( aSceneBounds );
    const glm::mat4 lightView   = Gfx_ComputeDirectionalLightView( aSunDirectionTowardLight, focusCenter, sceneReach );
    const float     padding     = Gfx_ComputeShadowOrthoPadding( aSceneBounds );

    Gfx_LightSpaceBounds sceneLight{};
    for ( const glm::vec3& corner : Gfx_BoundsCorners( aSceneBounds ) ) {
        Gfx_ExpandLightSpaceBounds( sceneLight, lightView, corner );
    }

    Gfx_KhronosShadowOrtho ortho{};
    ortho.myLeft   = sceneLight.myMin.x - padding;
    ortho.myRight  = sceneLight.myMax.x + padding;
    ortho.myBottom = sceneLight.myMin.y - padding;
    ortho.myTop    = sceneLight.myMax.y + padding;
    ortho.myNear   = -sceneLight.myMax.z - padding;
    ortho.myFar    = -sceneLight.myMin.z + padding;

    Gfx_SnapKhronosShadowOrthoToTexels( ortho, lightView, focusCenter, aShadowMapSize );

    Gfx_DirectionalShadowSetup setup{};
    setup.myLightViewProj        = Gfx_ComputeKhronosShadowMatrix( lightView, ortho );
    setup.myLightSpaceDepthRange = std::max( 0.001f, ortho.myFar - ortho.myNear );
    setup.myOrthoWidth           = std::max( 0.0f, ortho.myRight - ortho.myLeft );
    setup.myOrthoHeight          = std::max( 0.0f, ortho.myTop - ortho.myBottom );
    setup.myWorldTexelSize       = Gfx_ComputeShadowWorldTexelSize( setup.myOrthoWidth, setup.myOrthoHeight, aShadowMapSize );

    // Keep Khronos depth-bias defaults for stable directional shadow behavior.
    setup.myDepthBiasConstant = -1.4f;  // Khronos-recommended constant (depth-buffer units)
    setup.myDepthBiasSlope    = -1.7f;  // Khronos-recommended slope (depth-buffer units)
    return setup;
}

inline glm::mat4 Gfx_ComputeKhronosDirectionalShadowMatrixFromScene( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds, uint32_t aShadowMapSize ) {
    return Gfx_ComputeKhronosDirectionalShadowSetup( aSunDirectionTowardLight, aSceneBounds, aShadowMapSize ).myLightViewProj;
}

inline std::array< glm::vec3, 8 > Gfx_ComputeCameraFrustumSliceCorners( const glm::vec3& aEye, const glm::vec3& aForward, const glm::vec3& aRight, const glm::vec3& aUp,
                                                                        float aAspect, float aTanHalfFov, float aNearDist, float aFarDist ) {
    const float nearH = aNearDist * aTanHalfFov;
    const float nearW = nearH * aAspect;
    const float farH  = aFarDist * aTanHalfFov;
    const float farW  = farH * aAspect;

    const glm::vec3 nearCenter = aEye + aForward * aNearDist;
    const glm::vec3 farCenter  = aEye + aForward * aFarDist;

    return {
        nearCenter - aRight * nearW - aUp * nearH, nearCenter + aRight * nearW - aUp * nearH, nearCenter + aRight * nearW + aUp * nearH,
        nearCenter - aRight * nearW + aUp * nearH, farCenter - aRight * farW - aUp * farH,    farCenter + aRight * farW - aUp * farH,
        farCenter + aRight * farW + aUp * farH,    farCenter - aRight * farW + aUp * farH,
    };
}

inline void Gfx_ExtractPerspectiveLensFromProj( const glm::mat4& aProj, float& aOutNear, float& aOutFar, float& aOutFovDegrees, float& aOutAspect ) {
    // GLM/OpenGL RH perspective (clip Z [-1,1]): a=proj[2][2], b=proj[3][2] → near=b/(a-1), far=b/(a+1).
    // Vulkan Y-flip only changes [1][1] sign; abs() keeps FOV/aspect correct.
    const float tanHalfFov = std::max( 1e-4f, std::abs( 1.0f / aProj[ 1 ][ 1 ] ) );
    aOutFovDegrees         = glm::degrees( 2.0f * std::atan( tanHalfFov ) );
    aOutAspect             = std::max( 1e-4f, std::abs( aProj[ 1 ][ 1 ] / aProj[ 0 ][ 0 ] ) );
    const float a          = aProj[ 2 ][ 2 ];
    const float b          = aProj[ 3 ][ 2 ];
    aOutNear               = std::max( 0.01f, b / ( a - 1.0f ) );
    aOutFar                = std::max( aOutNear + 0.01f, b / ( a + 1.0f ) );
}

// True when world AABB overlaps the cascade light clip volume (Vulkan ZO: NDC xy [-1,1], z [0,1]).
// Conservative: corner-only test can miss rare straddling cases → keep draw (return true) if no valid corners.
// WARNING: far cascades still cover most of a large outdoor AABB; cull alone will not restore Sponza-class FPS on Bistro.
inline bool Gfx_BoundsOverlapsLightClip( const glm::mat4& aLightViewProj, const Gfx_Bounds& aWorldBounds ) {
    glm::vec3 ndcMin( std::numeric_limits< float >::max() );
    glm::vec3 ndcMax( std::numeric_limits< float >::lowest() );
    bool      any = false;
    for ( const glm::vec3& corner : Gfx_BoundsCorners( aWorldBounds ) ) {
        const glm::vec4 clip = aLightViewProj * glm::vec4( corner, 1.0f );
        if ( std::abs( clip.w ) < 1e-6f ) {
            continue;
        }
        const glm::vec3 ndc = glm::vec3( clip ) / clip.w;
        ndcMin              = glm::min( ndcMin, ndc );
        ndcMax              = glm::max( ndcMax, ndc );
        any                 = true;
    }
    if ( !any ) {
        return true;  // conservative: keep draw
    }
    constexpr float kPad = 0.05f;
    return !( ndcMax.x < -1.0f - kPad || ndcMin.x > 1.0f + kPad || ndcMax.y < -1.0f - kPad || ndcMin.y > 1.0f + kPad || ndcMax.z < 0.0f - kPad || ndcMin.z > 1.0f + kPad );
}

inline void Gfx_ComputeCascadeSplitDistances( uint32_t aCascadeCount, float aNearPlane, float aFarPlane, float aSplitLambda, glm::vec4& aOutSplits ) {
    const uint32_t count       = std::clamp( aCascadeCount, 1u, kGfxShadowCascadeCount );
    const float    clampedNear = std::max( aNearPlane, 0.01f );
    const float    clampedFar  = std::max( aFarPlane, clampedNear + 0.01f );
    const float    lambda      = std::clamp( aSplitLambda, 0.0f, 1.0f );
    aOutSplits                 = glm::vec4( clampedFar );

    for ( uint32_t i = 1; i < count; ++i ) {
        const float p            = static_cast< float >( i ) / static_cast< float >( count );
        const float logSplit     = clampedNear * std::pow( clampedFar / clampedNear, p );
        const float uniformSplit = clampedNear + ( clampedFar - clampedNear ) * p;
        aOutSplits[ i - 1u ]     = lambda * logSplit + ( 1.0f - lambda ) * uniformSplit;
    }
    aOutSplits.w = static_cast< float >( count );
}

inline Gfx_DirectionalShadowSetup Gfx_ComputeCascadeShadowMatrix( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds,
                                                                  const std::array< glm::vec3, 8 >& aSliceCorners, const glm::vec3& aSnapFocusWorld,
                                                                  uint32_t aShadowMapSize ) {
    // Keep the light basis anchored to the scene. A view centered on the moving
    // slice makes focusLight.xy approximately zero, defeating texel snapping.
    const glm::vec3 focusCenter = Gfx_BoundsCenter( aSceneBounds );
    const float     sceneReach  = Gfx_ComputeDirectionalLightReach( aSceneBounds );
    const glm::mat4 lightView   = Gfx_ComputeDirectionalLightView( aSunDirectionTowardLight, focusCenter, sceneReach );
    const float     padding     = Gfx_ComputeShadowOrthoPadding( aSceneBounds );

    float sliceRadius = 0.0f;
    for ( const glm::vec3& corner : aSliceCorners ) {
        sliceRadius = std::max( sliceRadius, glm::length( corner - aSnapFocusWorld ) );
    }
    // A sphere keeps the footprint constant during camera rotation. Quantize
    // its radius to remove floating-point drift and reserve a PCF border.
    sliceRadius = std::ceil( sliceRadius * 16.0f ) / 16.0f;
    sliceRadius *= float( std::max( aShadowMapSize, 8u ) ) / float( std::max( aShadowMapSize, 8u ) - 4u );

    Gfx_LightSpaceBounds sceneLight{};
    for ( const glm::vec3& corner : Gfx_BoundsCorners( aSceneBounds ) ) {
        Gfx_ExpandLightSpaceBounds( sceneLight, lightView, corner );
    }

    Gfx_KhronosShadowOrtho ortho{};
    const glm::vec2        sceneMinimum = glm::vec2( sceneLight.myMin ) - padding;
    const glm::vec2        sceneMaximum = glm::vec2( sceneLight.myMax ) + padding;
    const glm::vec2        halfSize     = glm::min( glm::vec2( sliceRadius ), ( sceneMaximum - sceneMinimum ) * 0.5f );
    glm::vec2              center       = glm::vec2( lightView * glm::vec4( aSnapFocusWorld, 1.0f ) );
    center                              = glm::clamp( center, sceneMinimum + halfSize, sceneMaximum - halfSize );

    // Snap the final bounds' center in a fixed light coordinate system. Width
    // never changes with the moving slice/scene intersection.
    const glm::vec2 texelSize = halfSize * 2.0f / float( std::max( aShadowMapSize, 1u ) );
    center                    = glm::floor( center / texelSize + 0.5f ) * texelSize;
    ortho.myLeft              = center.x - halfSize.x;
    ortho.myRight             = center.x + halfSize.x;
    ortho.myBottom            = center.y - halfSize.y;
    ortho.myTop               = center.y + halfSize.y;
    // A caster outside the camera slice can still shadow its receivers. Restrict XY to the
    // receiver footprint, but retain the scene's full light-space depth interval.
    ortho.myNear = -sceneLight.myMax.z - padding;
    ortho.myFar  = -sceneLight.myMin.z + padding;

    if ( ortho.myRight <= ortho.myLeft || ortho.myTop <= ortho.myBottom || ortho.myFar <= ortho.myNear ) {
        ortho.myLeft   = sceneLight.myMin.x - padding;
        ortho.myRight  = sceneLight.myMax.x + padding;
        ortho.myBottom = sceneLight.myMin.y - padding;
        ortho.myTop    = sceneLight.myMax.y + padding;
        ortho.myNear   = -sceneLight.myMax.z - padding;
        ortho.myFar    = -sceneLight.myMin.z + padding;
    }

    Gfx_DirectionalShadowSetup setup{};
    setup.myLightViewProj        = Gfx_ComputeKhronosShadowMatrix( lightView, ortho );
    setup.myLightSpaceDepthRange = std::max( 0.001f, ortho.myFar - ortho.myNear );
    setup.myOrthoWidth           = std::max( 0.0f, ortho.myRight - ortho.myLeft );
    setup.myOrthoHeight          = std::max( 0.0f, ortho.myTop - ortho.myBottom );
    setup.myWorldTexelSize       = Gfx_ComputeShadowWorldTexelSize( setup.myOrthoWidth, setup.myOrthoHeight, aShadowMapSize );
    setup.myDepthBiasConstant    = -1.4f;
    setup.myDepthBiasSlope       = -1.7f;
    return setup;
}

// Stable CSM: practical splits, rotation-invariant footprints, scene-anchored
// texel grids, and overlapping slices for a continuous cascade transition.
inline Gfx_CsmSetup Gfx_ComputeCsmSetup( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds, const glm::vec3& aCameraEye, const glm::mat4& aCameraView,
                                         const Gfx_CsmParams& aParams, uint32_t aShadowMapSize ) {
    const uint32_t  cascadeCount = std::clamp( aParams.myCascadeCount, 1u, kGfxShadowCascadeCount );
    const glm::mat3 viewRot      = glm::transpose( glm::mat3( aCameraView ) );  // view -> world rotation
    const glm::vec3 forward      = glm::normalize( viewRot * glm::vec3( 0.0f, 0.0f, -1.0f ) );

    Gfx_CsmSetup setup{};
    setup.myMapSize             = aShadowMapSize > 0u ? aShadowMapSize : 1024u;
    setup.myNearPlane           = std::max( aParams.myNearPlane, 0.01f );
    setup.myFarPlane            = std::max( aParams.myFarPlane, setup.myNearPlane + 0.01f );
    setup.myCascadeFadeFraction = std::clamp( aParams.myCascadeFadeFraction, 0.0f, 0.25f );
    setup.myShadowViewDepth     = glm::vec4( forward, -glm::dot( forward, aCameraEye ) );
    Gfx_ComputeCascadeSplitDistances( cascadeCount, setup.myNearPlane, setup.myFarPlane, aParams.mySplitLambda, setup.myCascadeSplits );

    if ( cascadeCount == 1u ) {
        setup.myCascades[ 0 ]      = Gfx_ComputeKhronosDirectionalShadowSetup( aSunDirectionTowardLight, aSceneBounds, setup.myMapSize );
        setup.myLightViewProj[ 0 ] = setup.myCascades[ 0 ].myLightViewProj;
        return setup;
    }

    const glm::vec3 right   = glm::normalize( viewRot * glm::vec3( 1.0f, 0.0f, 0.0f ) );
    const glm::vec3 up      = glm::normalize( viewRot * glm::vec3( 0.0f, 1.0f, 0.0f ) );
    const float     tanHalf = std::tan( glm::radians( aParams.myFovDegrees ) * 0.5f );

    float prevSplit = setup.myNearPlane;
    float sliceNear = prevSplit;
    for ( uint32_t cascade = 0; cascade < cascadeCount; ++cascade ) {
        const float     splitFar = cascade + 1u < cascadeCount ? setup.myCascadeSplits[ cascade ] : setup.myFarPlane;
        const auto      corners  = Gfx_ComputeCameraFrustumSliceCorners( aCameraEye, forward, right, up, aParams.myAspect, tanHalf, sliceNear, splitFar );
        const glm::vec3 sliceCenter =
            ( corners[ 0 ] + corners[ 1 ] + corners[ 2 ] + corners[ 3 ] + corners[ 4 ] + corners[ 5 ] + corners[ 6 ] + corners[ 7 ] ) * ( 1.0f / 8.0f );

        setup.myCascades[ cascade ]      = Gfx_ComputeCascadeShadowMatrix( aSunDirectionTowardLight, aSceneBounds, corners, sliceCenter, setup.myMapSize );
        setup.myLightViewProj[ cascade ] = setup.myCascades[ cascade ].myLightViewProj;
        // Match Pbr_ShadowVisibilityArray's blend interval in the preceding slice.
        sliceNear = splitFar - ( splitFar - prevSplit ) * setup.myCascadeFadeFraction;
        prevSplit = splitFar;
    }
    return setup;
}

}  // namespace Gfx_LightingMath
