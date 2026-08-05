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

struct Gfx_CascadedShadowSetup {
    std::array< Gfx_DirectionalShadowSetup, kGfxShadowCascadeCount > myCascades{};
    std::array< float, kGfxShadowCascadeCount >                      mySplitDistances{};
    std::array< glm::vec4, kGfxShadowCascadeCount >                  myAtlasScaleOffset{};  // xy = scale, zw = offset
    glm::vec3                                                        myViewWorldPos{ 0.0f };
    glm::vec3                                                        myViewForward{ 0.0f, 0.0f, -1.0f };
    uint32_t                                                         myCascadeCount = kGfxShadowCascadeCount;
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
    aProjection[ 1 ][ 1 ] *= -1.0f;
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
    ( void )aShadowMapSize;
    setup.myDepthBiasConstant = -1.4f;  // Khronos-recommended constant (depth-buffer units)
    setup.myDepthBiasSlope    = -1.7f;  // Khronos-recommended slope (depth-buffer units)
    return setup;
}

inline glm::mat4 Gfx_ComputeKhronosDirectionalShadowMatrixFromScene( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds, uint32_t aShadowMapSize ) {
    return Gfx_ComputeKhronosDirectionalShadowSetup( aSunDirectionTowardLight, aSceneBounds, aShadowMapSize ).myLightViewProj;
}

inline void Gfx_ExpandWorldBounds( Gfx_Bounds& aBounds, const glm::vec3& aWorldPoint ) {
    aBounds.myMin = glm::min( aBounds.myMin, aWorldPoint );
    aBounds.myMax = glm::max( aBounds.myMax, aWorldPoint );
}

inline std::array< glm::vec3, 8 > Gfx_ComputeCameraFrustumSliceCorners( const glm::mat4& aCameraView, const glm::mat4& aCameraProj, const glm::vec3& aCameraEye,
                                                                        float aNearDist, float aFarDist ) {
    const glm::mat4 invView = glm::inverse( aCameraView );
    const glm::vec3 right   = glm::normalize( glm::vec3( invView[ 0 ] ) );
    const glm::vec3 up      = glm::normalize( glm::vec3( invView[ 1 ] ) );
    const glm::vec3 forward = glm::normalize( -glm::vec3( invView[ 2 ] ) );

    const float tanX = aCameraProj[ 0 ][ 0 ] != 0.0f ? 1.0f / std::abs( aCameraProj[ 0 ][ 0 ] ) : 1.0f;
    const float tanY = aCameraProj[ 1 ][ 1 ] != 0.0f ? 1.0f / std::abs( aCameraProj[ 1 ][ 1 ] ) : 1.0f;

    auto makeCorner = [ & ]( float aDistance, float aX, float aY ) {
        const glm::vec3 center = aCameraEye + forward * aDistance;
        return center + right * ( aX * aDistance * tanX ) + up * ( aY * aDistance * tanY );
    };

    return { makeCorner( aNearDist, -1.0f, -1.0f ), makeCorner( aNearDist, 1.0f, -1.0f ), makeCorner( aNearDist, -1.0f, 1.0f ), makeCorner( aNearDist, 1.0f, 1.0f ),
             makeCorner( aFarDist, -1.0f, -1.0f ),  makeCorner( aFarDist, 1.0f, -1.0f ),  makeCorner( aFarDist, -1.0f, 1.0f ),  makeCorner( aFarDist, 1.0f, 1.0f ) };
}

inline glm::vec3 Gfx_ComputeCameraForward( const glm::mat4& aCameraView ) {
    const glm::mat4 invView = glm::inverse( aCameraView );
    return glm::normalize( -glm::vec3( invView[ 2 ] ) );
}

inline Gfx_DirectionalShadowSetup Gfx_ComputeCascadeShadowSetup( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds,
                                                                 const std::array< glm::vec3, 8 >& aSliceCorners, uint32_t aCascadeMapSize ) {
    Gfx_Bounds sliceBounds{};
    sliceBounds.myMin = glm::vec3( std::numeric_limits< float >::max() );
    sliceBounds.myMax = glm::vec3( std::numeric_limits< float >::lowest() );
    for ( const glm::vec3& corner : aSliceCorners ) {
        Gfx_ExpandWorldBounds( sliceBounds, corner );
    }

    const glm::vec3 focusCenter = Gfx_BoundsCenter( sliceBounds );
    const float     sceneReach  = Gfx_ComputeDirectionalLightReach( aSceneBounds );
    const glm::mat4 lightView   = Gfx_ComputeDirectionalLightView( aSunDirectionTowardLight, focusCenter, sceneReach );

    Gfx_LightSpaceBounds sliceLight{};
    for ( const glm::vec3& corner : aSliceCorners ) {
        Gfx_ExpandLightSpaceBounds( sliceLight, lightView, corner );
    }

    Gfx_LightSpaceBounds sceneLight{};
    for ( const glm::vec3& corner : Gfx_BoundsCorners( aSceneBounds ) ) {
        Gfx_ExpandLightSpaceBounds( sceneLight, lightView, corner );
    }

    const float orthoWidthNoPad  = std::max( 0.001f, sliceLight.myMax.x - sliceLight.myMin.x );
    const float orthoHeightNoPad = std::max( 0.001f, sliceLight.myMax.y - sliceLight.myMin.y );
    const float texelNoPad       = Gfx_ComputeShadowWorldTexelSize( orthoWidthNoPad, orthoHeightNoPad, aCascadeMapSize );
    const float padding          = std::max( texelNoPad * 4.0f, std::max( orthoWidthNoPad, orthoHeightNoPad ) * 0.02f );

    Gfx_KhronosShadowOrtho ortho{};
    ortho.myLeft   = sliceLight.myMin.x - padding;
    ortho.myRight  = sliceLight.myMax.x + padding;
    ortho.myBottom = sliceLight.myMin.y - padding;
    ortho.myTop    = sliceLight.myMax.y + padding;
    ortho.myNear   = -sceneLight.myMax.z - padding;
    ortho.myFar    = -sceneLight.myMin.z + padding;
    Gfx_SnapKhronosShadowOrthoToTexels( ortho, lightView, focusCenter, aCascadeMapSize );

    Gfx_DirectionalShadowSetup setup{};
    setup.myLightViewProj        = Gfx_ComputeKhronosShadowMatrix( lightView, ortho );
    setup.myLightSpaceDepthRange = std::max( 0.001f, ortho.myFar - ortho.myNear );
    setup.myOrthoWidth           = std::max( 0.0f, ortho.myRight - ortho.myLeft );
    setup.myOrthoHeight          = std::max( 0.0f, ortho.myTop - ortho.myBottom );
    setup.myWorldTexelSize       = Gfx_ComputeShadowWorldTexelSize( setup.myOrthoWidth, setup.myOrthoHeight, aCascadeMapSize );
    setup.myDepthBiasConstant    = -1.4f;
    setup.myDepthBiasSlope       = -1.7f;
    return setup;
}

inline Gfx_CascadedShadowSetup Gfx_ComputeKhronosCascadedDirectionalShadowSetup( const glm::vec3& aSunDirectionTowardLight, const Gfx_Bounds& aSceneBounds,
                                                                                 const glm::mat4& aCameraView, const glm::mat4& aCameraProj, const glm::vec3& aCameraEye,
                                                                                 uint32_t aCascadeMapSize, uint32_t aCascadeCount, float aMaxDistance, float aSplitLambda ) {
    constexpr float kNearDistance = 0.1f;
    const uint32_t  cascadeCount  = std::clamp( aCascadeCount, 1u, kGfxShadowCascadeCount );
    const float     maxDistance   = std::max( kNearDistance + 1.0f, aMaxDistance );
    const float     splitLambda   = std::clamp( aSplitLambda, 0.0f, 1.0f );

    Gfx_CascadedShadowSetup setup{};
    setup.myCascadeCount = cascadeCount;
    setup.myViewWorldPos = aCameraEye;
    setup.myViewForward  = Gfx_ComputeCameraForward( aCameraView );
    for ( uint32_t i = 0; i < cascadeCount; ++i ) {
        const float p               = static_cast< float >( i + 1u ) / static_cast< float >( cascadeCount );
        const float uniform         = kNearDistance + ( maxDistance - kNearDistance ) * p;
        const float log             = kNearDistance * std::pow( maxDistance / kNearDistance, p );
        setup.mySplitDistances[ i ] = splitLambda * log + ( 1.0f - splitLambda ) * uniform;
    }
    setup.mySplitDistances[ cascadeCount - 1u ] = maxDistance;
    for ( uint32_t i = cascadeCount; i < kGfxShadowCascadeCount; ++i ) {
        setup.mySplitDistances[ i ] = maxDistance;
    }

    float prevSplit = kNearDistance;
    for ( uint32_t i = 0; i < cascadeCount; ++i ) {
        const float split     = setup.mySplitDistances[ i ];
        const auto  corners   = Gfx_ComputeCameraFrustumSliceCorners( aCameraView, aCameraProj, aCameraEye, prevSplit, split );
        setup.myCascades[ i ] = Gfx_ComputeCascadeShadowSetup( aSunDirectionTowardLight, aSceneBounds, corners, aCascadeMapSize );

        const float atlasScale        = 0.5f;
        const float atlasX            = static_cast< float >( i % 2u ) * atlasScale;
        const float atlasY            = static_cast< float >( i / 2u ) * atlasScale;
        setup.myAtlasScaleOffset[ i ] = glm::vec4( atlasScale, atlasScale, atlasX, atlasY );
        prevSplit                     = split;
    }
    return setup;
}

}  // namespace Gfx_LightingMath
