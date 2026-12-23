#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cstdint>

constexpr uint32_t kGpuMaxShadowCascades = 4u;

enum class Gpu_ShadowRecordMode : uint32_t {
    DirectDynamicUbo   = 0,
    DirectObjectTable  = 1,
    IndirectCpu        = 2,
    IndirectGpuShared  = 3,
    IndirectGpuCascade = 4,
};

enum class Gpu_ShadowRecordFallbackReason : uint32_t {
    None                     = 0,
    ShadowsDisabled          = 1,
    ObjectTableMissing       = 2,
    IndirectCpuMissing       = 3,
    IndirectCountUnsupported = 4,
    IndirectGpuMissing       = 5,
};

inline const char* Gpu_ShadowRecordModeLabel( Gpu_ShadowRecordMode aMode ) {
    switch ( aMode ) {
    case Gpu_ShadowRecordMode::DirectDynamicUbo:
        return "directDynamicUbo";
    case Gpu_ShadowRecordMode::DirectObjectTable:
        return "directObjectTable";
    case Gpu_ShadowRecordMode::IndirectCpu:
        return "indirectCpu";
    case Gpu_ShadowRecordMode::IndirectGpuShared:
        return "indirectGpuShared";
    case Gpu_ShadowRecordMode::IndirectGpuCascade:
        return "indirectGpuCascade";
    default:
        return "unknown";
    }
}

inline const char* Gpu_ShadowRecordFallbackReasonLabel( Gpu_ShadowRecordFallbackReason aReason ) {
    switch ( aReason ) {
    case Gpu_ShadowRecordFallbackReason::None:
        return "none";
    case Gpu_ShadowRecordFallbackReason::ShadowsDisabled:
        return "shadowsDisabled";
    case Gpu_ShadowRecordFallbackReason::ObjectTableMissing:
        return "objectTableMissing";
    case Gpu_ShadowRecordFallbackReason::IndirectCpuMissing:
        return "indirectCpuMissing";
    case Gpu_ShadowRecordFallbackReason::IndirectCountUnsupported:
        return "indirectCountUnsupported";
    case Gpu_ShadowRecordFallbackReason::IndirectGpuMissing:
        return "indirectGpuMissing";
    default:
        return "unknown";
    }
}

// std140 UBO — Set 0 binding eVk_LightingGlobalsBinding.
// myLightViewProj: up to 4 CSM cascade matrices (Vulkan ZO clip Z [0,1]).
// myShadowParams: x = SSR enabled (0/1), y = specular occlusion enabled (0/1), z = shadow compare, w = 1/shadowMapSize.
// myCascadeSplits: xyz = cascade far distances in view space (positive); w = active cascade count (1–4).
// myCascadeTexelSize: world-space texel size per layer.
// myShadowExtra: x = effective far, y = normal bias in texels, z = fade fraction, w = near.
// myShadowViewDepth: dot with homogeneous world position for unjittered forward distance.
struct Gpu_LightingGlobals {
    alignas( 16 ) std::array< glm::mat4, kGpuMaxShadowCascades > myLightViewProj{};
    alignas( 16 ) glm::vec4 myShadowParams{ 0.0f, 0.0f, 1.0f, 0.0f };
    alignas( 16 ) glm::vec4 myIblParams{ 1.0f, 1.0f, 0.0f, 0.0f };
    alignas( 16 ) glm::vec4 myCascadeSplits{ 0.0f, 0.0f, 0.0f, 1.0f };
    alignas( 16 ) glm::vec4 myCascadeTexelSize{ 0.0f };
    alignas( 16 ) glm::vec4 myShadowExtra{ 160.0f, 0.75f, 0.04f, 0.1f };
    alignas( 16 ) glm::vec4 myShadowViewDepth{ 0.0f, 0.0f, -1.0f, 0.0f };
};

static_assert( sizeof( Gpu_LightingGlobals ) == 352, "Gpu_LightingGlobals must be std140-compatible (352 bytes)" );

struct Gpu_LightingSettings {
    bool                 myShadowsEnabled            = true;
    Gpu_ShadowRecordMode myShadowRecordMode          = Gpu_ShadowRecordMode::DirectDynamicUbo;
    uint32_t             myCascadeCount              = 2u;
    float                myCascadeSplitLambda        = 0.65f;
    float                myCascadeDebugTint          = 0.0f;
    float                myShadowMaxDistance         = 160.0f;
    float                myShadowNormalBiasTexels    = 0.75f;
    float                myShadowCascadeFadeFraction = 0.04f;

    bool      myIblEnabled                  = true;
    float     myIblIntensity                = 1.35f;
    bool      mySpecularOcclusionEnabled    = true;
    bool      mySsrEnabled                  = false;
    float     mySsrMaxRoughness             = 0.6f;  // ORM texture determines reflective surfaces
    float     mySsrMaxDistance              = 40.0f;
    float     mySsrThickness                = 0.04f;  // tighter Hi-Z hit slab
    uint32_t  mySsrMaxSteps                 = 96u;
    float     mySsrHistoryDepthReject       = 0.12f;   // stricter temporal reprojection
    float     mySsrEdgeFadeMargin           = 0.045f;  // UV margin — fade near screen borders
    float     mySsrRoughnessFadeStart       = 0.5f;    // smoothstep begins at maxRoughness * this
    float     mySsrDielectricScale          = 0.35f;   // confidence floor for low-metallic surfaces
    float     mySsrMinConfidence            = 0.1f;    // reject weak hits below this alpha
    bool      mySpecularOcclusionUseCones   = false;   // Phase C: bent-normal cones (requires GTAO AO method)
    bool      myLocalReflectionProbeEnabled = false;   // Phase C: parallax box probe (mutually exclusive with DDGI volume fields)
    float     myLocalProbeIntensity         = 1.0f;
    glm::vec3 myLocalProbeCenter{ 0.0f, 2.5f, 0.0f };
    float     myLocalProbePad0 = 0.0f;
    glm::vec3 myLocalProbeExtents{ 12.0f, 6.0f, 12.0f };
    float     myLocalProbePad1      = 0.0f;
    bool      myDdgiEnabled         = false;
    bool      myDdgiAutoFitVolume   = true;
    bool      myDdgiRefitRequested  = false;  // session-only UI action; consumed by DDGI orchestration
    bool      myDdgiStaggeredUpdate = true;
    float     myDdgiIntensity       = 1.0f;  // physical diffuse GI scale; traced sky replaces diffuse IBL
    float     myDdgiDebugOverlay    = 0.0f;
    float     myDdgiHistoryBlend    = 0.9f;
    uint32_t  myDdgiProbeCountX     = 12u;
    uint32_t  myDdgiProbeCountY     = 8u;
    uint32_t  myDdgiProbeCountZ     = 12u;
    uint32_t  myDdgiUpdateBudget    = 64u;
    glm::vec3 myDdgiVolumeCenter{ 0.0f, 0.0f, 1.0f };
    float     myDdgiVolumePad0 = 0.0f;
    glm::vec3 myDdgiVolumeExtents{ 20.0f, 20.0f, 8.0f };
    float     myDdgiVolumePad1 = 0.0f;
};

inline Gpu_LightingGlobals Gpu_BuildLightingGlobals( const Gpu_LightingSettings& aSettings, const std::array< glm::mat4, kGpuMaxShadowCascades >& aLightViewProj,
                                                     const glm::vec4& aCascadeSplits, float aPrefilterMaxMipLevel, bool aEnableShadowCompare, uint32_t aShadowMapSize ) {
    Gpu_LightingGlobals globals{};
    globals.myLightViewProj  = aLightViewProj;
    globals.myCascadeSplits  = aCascadeSplits;
    globals.myShadowParams.x = aSettings.mySsrEnabled ? 1.0f : 0.0f;
    globals.myShadowParams.y = aSettings.mySpecularOcclusionEnabled ? 1.0f : 0.0f;
    globals.myShadowParams.z = aEnableShadowCompare ? 1.0f : 0.0f;
    globals.myShadowParams.w = aShadowMapSize > 0u ? 1.0f / static_cast< float >( aShadowMapSize ) : 0.0f;
    globals.myShadowExtra.x  = aSettings.myShadowMaxDistance;
    globals.myShadowExtra.y  = std::clamp( aSettings.myShadowNormalBiasTexels, 0.0f, 4.0f );
    globals.myShadowExtra.z  = std::clamp( aSettings.myShadowCascadeFadeFraction, 0.0f, 0.25f );
    globals.myIblParams.x    = aSettings.myIblIntensity;
    globals.myIblParams.y    = aSettings.myIblEnabled ? 1.0f : 0.0f;
    globals.myIblParams.z    = aPrefilterMaxMipLevel;
    globals.myIblParams.w    = aSettings.myCascadeDebugTint;
    return globals;
}
