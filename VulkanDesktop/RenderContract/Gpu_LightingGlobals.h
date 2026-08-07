#pragma once

#include <glm/glm.hpp>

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
// myShadowParams: x = SSR enabled (0/1), y = specular occlusion enabled (0/1), z = shadow compare, w = active cascade count.
// myShadowExtra: x = 1/atlasSize, y = normalBiasTexels, z = cascadeFadeFraction, w = unused.
struct Gpu_LightingGlobals {
    alignas( 16 ) glm::mat4 myLightViewProj[ kGpuMaxShadowCascades ]{};
    alignas( 16 ) glm::vec4 myCascadeSplits{ 0.0f };
    alignas( 16 ) glm::vec4 myCascadeTexelSize{ 0.0f };
    alignas( 16 ) glm::vec4 myCascadeAtlasScaleOffset[ kGpuMaxShadowCascades ]{};
    alignas( 16 ) glm::vec4 myShadowParams{ 0.0f, 0.0f, 1.0f, 1.0f };
    alignas( 16 ) glm::vec4 myShadowExtra{ 0.0f, 0.75f, 0.08f, 0.0f };
    alignas( 16 ) glm::vec4 myShadowViewWorldPos{ 0.0f, 0.0f, 0.0f, 1.0f };
    alignas( 16 ) glm::vec4 myShadowViewForward{ 0.0f, 0.0f, -1.0f, 0.0f };
    alignas( 16 ) glm::vec4 myIblParams{ 1.0f, 1.0f, 0.0f, 0.0f };
};

static_assert( sizeof( Gpu_LightingGlobals ) == 432, "Gpu_LightingGlobals must be std140-compatible (432 bytes)" );

struct Gpu_LightingSettings {
    bool                 myShadowsEnabled              = true;
    Gpu_ShadowRecordMode myShadowRecordMode            = Gpu_ShadowRecordMode::DirectDynamicUbo;
    uint32_t             myShadowCascadeCount          = 4u;
    float                myShadowMaxDistance           = 160.0f;
    float                myShadowSplitLambda           = 0.55f;
    float                myShadowNormalBiasTexels      = 0.75f;
    float                myShadowCascadeFadeFraction   = 0.04f;
    bool                 myIblEnabled                  = true;
    float                myIblIntensity                = 1.35f;
    bool                 mySpecularOcclusionEnabled    = true;
    bool                 mySsrEnabled                  = false;
    float                mySsrMaxRoughness             = 0.35f;
    float                mySsrMaxDistance              = 40.0f;
    float                mySsrThickness                = 0.05f;
    uint32_t             mySsrMaxSteps                 = 32u;
    float                mySsrHistoryDepthReject       = 0.15f;  // temporal SSR: world-space reject sigma (see Ssr_SampleLitHdrHistory)
    bool                 mySpecularOcclusionUseCones   = false;  // Phase C: bent-normal cones (requires GTAO AO method)
    bool                 myLocalReflectionProbeEnabled = false;  // Phase C: parallax box probe (mutually exclusive with DDGI volume fields)
    float                myLocalProbeIntensity         = 1.0f;
    glm::vec3            myLocalProbeCenter{ 0.0f, 2.5f, 0.0f };
    float                myLocalProbePad0 = 0.0f;
    glm::vec3            myLocalProbeExtents{ 12.0f, 6.0f, 12.0f };
    float                myLocalProbePad1      = 0.0f;
    bool                 myDdgiEnabled         = false;
    bool                 myDdgiStaggeredUpdate = true;
    float                myDdgiIntensity       = 1.0f;
    float                myDdgiDebugOverlay    = 0.0f;
    float                myDdgiHistoryBlend    = 0.9f;
    uint32_t             myDdgiProbeCountX     = 12u;
    uint32_t             myDdgiProbeCountY     = 8u;
    uint32_t             myDdgiProbeCountZ     = 12u;
    uint32_t             myDdgiUpdateBudget    = 64u;
    glm::vec3            myDdgiVolumeCenter{ 0.0f, 0.0f, 1.0f };
    float                myDdgiVolumePad0 = 0.0f;
    glm::vec3            myDdgiVolumeExtents{ 20.0f, 20.0f, 8.0f };
    float                myDdgiVolumePad1 = 0.0f;
};

// Contract helper: caller provides shadow-compare decision to keep RenderContract independent from higher-level lighting math.
inline Gpu_LightingGlobals Gpu_BuildLightingGlobals( const Gpu_LightingSettings& aSettings, const glm::mat4& aLightViewProj, float aPrefilterMaxMipLevel,
                                                     bool aEnableShadowCompare, uint32_t aShadowMapSize ) {
    Gpu_LightingGlobals globals{};
    for ( uint32_t i = 0; i < kGpuMaxShadowCascades; ++i ) {
        globals.myLightViewProj[ i ]           = aLightViewProj;
        globals.myCascadeAtlasScaleOffset[ i ] = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f );
        globals.myCascadeSplits[ i ]           = 256.0f;
        globals.myCascadeTexelSize[ i ]        = 0.0f;
    }
    globals.myShadowParams.x = aSettings.mySsrEnabled ? 1.0f : 0.0f;
    globals.myShadowParams.y = aSettings.mySpecularOcclusionEnabled ? 1.0f : 0.0f;
    globals.myShadowParams.z = aEnableShadowCompare ? 1.0f : 0.0f;
    globals.myShadowParams.w = 1.0f;
    globals.myShadowExtra.x  = aShadowMapSize > 0u ? 1.0f / static_cast< float >( aShadowMapSize ) : 0.0f;
    globals.myIblParams.x    = aSettings.myIblIntensity;
    globals.myIblParams.y    = aSettings.myIblEnabled ? 1.0f : 0.0f;
    globals.myIblParams.z    = aPrefilterMaxMipLevel;
    return globals;
}
