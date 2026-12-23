#include "Util_TuningPrefs.h"

#include "../Gfx/PostEffect/Gfx_AoMethod.h"
#include "Util_Logger.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace Util_TuningPrefs {
namespace {

    nlohmann::json Vec4ToJson( const glm::vec4& aVec ) {
        return nlohmann::json::array( { aVec.x, aVec.y, aVec.z, aVec.w } );
    }

    glm::vec4 JsonToVec4( const nlohmann::json& aJson ) {
        if ( !aJson.is_array() || aJson.size() != 4 ) {
            throw std::runtime_error( "tuning: expected vec4 array" );
        }
        return glm::vec4( aJson[ 0 ].get< float >(), aJson[ 1 ].get< float >(), aJson[ 2 ].get< float >(), aJson[ 3 ].get< float >() );
    }

    glm::vec3 JsonToVec3( const nlohmann::json& aJson ) {
        if ( !aJson.is_array() || aJson.size() != 3 ) {
            throw std::runtime_error( "tuning: expected vec3 array" );
        }
        return glm::vec3( aJson[ 0 ].get< float >(), aJson[ 1 ].get< float >(), aJson[ 2 ].get< float >() );
    }

    const char* AoMethodToString( Gfx_AoMethod aMethod ) {
        return Gfx_AoMethodLabel( aMethod );
    }

    Gfx_AoMethod AoMethodFromString( const std::string& aName ) {
        if ( aName == Gfx_AoMethodLabel( Gfx_AoMethod::ClassicSsao ) ) {
            return Gfx_AoMethod::ClassicSsao;
        }
        if ( aName == Gfx_AoMethodLabel( Gfx_AoMethod::HbaoPlus ) ) {
            return Gfx_AoMethod::HbaoPlus;
        }
        if ( aName == Gfx_AoMethodLabel( Gfx_AoMethod::Gtao ) ) {
            return Gfx_AoMethod::Gtao;
        }
        throw std::runtime_error( "tuning: unknown AO method: " + aName );
    }

    Gpu_ShadowRecordMode ShadowRecordModeFromString( const std::string& aName ) {
        if ( aName == Gpu_ShadowRecordModeLabel( Gpu_ShadowRecordMode::DirectDynamicUbo ) ) {
            return Gpu_ShadowRecordMode::DirectDynamicUbo;
        }
        if ( aName == Gpu_ShadowRecordModeLabel( Gpu_ShadowRecordMode::DirectObjectTable ) ) {
            return Gpu_ShadowRecordMode::DirectObjectTable;
        }
        if ( aName == Gpu_ShadowRecordModeLabel( Gpu_ShadowRecordMode::IndirectCpu ) ) {
            return Gpu_ShadowRecordMode::IndirectCpu;
        }
        if ( aName == Gpu_ShadowRecordModeLabel( Gpu_ShadowRecordMode::IndirectGpuShared ) ) {
            return Gpu_ShadowRecordMode::IndirectGpuShared;
        }
        if ( aName == Gpu_ShadowRecordModeLabel( Gpu_ShadowRecordMode::IndirectGpuCascade ) ) {
            return Gpu_ShadowRecordMode::IndirectGpuCascade;
        }
        throw std::runtime_error( "tuning: unknown shadow record mode: " + aName );
    }

    nlohmann::json LightingToJson( const Gfx_LightingSettings& aLighting ) {
        return nlohmann::json{
            { "shadowsEnabled", aLighting.myShadowsEnabled },
            { "shadowRecordMode", Gpu_ShadowRecordModeLabel( aLighting.myShadowRecordMode ) },
            { "shadowMaxDistance", aLighting.myShadowMaxDistance },
            { "shadowNormalBiasTexels", aLighting.myShadowNormalBiasTexels },
            { "shadowCascadeFadeFraction", aLighting.myShadowCascadeFadeFraction },
            { "cascadeCount", aLighting.myCascadeCount },
            { "cascadeSplitLambda", aLighting.myCascadeSplitLambda },
            { "cascadeDebugTint", aLighting.myCascadeDebugTint },
            { "iblEnabled", aLighting.myIblEnabled },
            { "iblIntensity", aLighting.myIblIntensity },
            { "specularOcclusionEnabled", aLighting.mySpecularOcclusionEnabled },
            { "ssrEnabled", aLighting.mySsrEnabled },
            { "ssrMaxRoughness", aLighting.mySsrMaxRoughness },
            { "ssrMaxDistance", aLighting.mySsrMaxDistance },
            { "ssrThickness", aLighting.mySsrThickness },
            { "ssrMaxSteps", aLighting.mySsrMaxSteps },
            { "ssrHistoryDepthReject", aLighting.mySsrHistoryDepthReject },
            { "ssrEdgeFadeMargin", aLighting.mySsrEdgeFadeMargin },
            { "ssrRoughnessFadeStart", aLighting.mySsrRoughnessFadeStart },
            { "ssrDielectricScale", aLighting.mySsrDielectricScale },
            { "ssrMinConfidence", aLighting.mySsrMinConfidence },
            { "specularOcclusionUseCones", aLighting.mySpecularOcclusionUseCones },
            { "localReflectionProbeEnabled", aLighting.myLocalReflectionProbeEnabled },
            { "localProbeIntensity", aLighting.myLocalProbeIntensity },
            { "localProbeCenter", nlohmann::json::array( { aLighting.myLocalProbeCenter.x, aLighting.myLocalProbeCenter.y, aLighting.myLocalProbeCenter.z } ) },
            { "localProbeExtents", nlohmann::json::array( { aLighting.myLocalProbeExtents.x, aLighting.myLocalProbeExtents.y, aLighting.myLocalProbeExtents.z } ) },
            { "ddgiEnabled", aLighting.myDdgiEnabled },
            { "ddgiAutoFitVolume", aLighting.myDdgiAutoFitVolume },
            { "ddgiStaggeredUpdate", aLighting.myDdgiStaggeredUpdate },
            { "ddgiIntensity", aLighting.myDdgiIntensity },
            { "ddgiDebugOverlay", aLighting.myDdgiDebugOverlay },
            { "ddgiHistoryBlend", aLighting.myDdgiHistoryBlend },
            { "ddgiProbeCountX", aLighting.myDdgiProbeCountX },
            { "ddgiProbeCountY", aLighting.myDdgiProbeCountY },
            { "ddgiProbeCountZ", aLighting.myDdgiProbeCountZ },
            { "ddgiUpdateBudget", aLighting.myDdgiUpdateBudget },
            { "ddgiVolumeCenter", nlohmann::json::array( { aLighting.myDdgiVolumeCenter.x, aLighting.myDdgiVolumeCenter.y, aLighting.myDdgiVolumeCenter.z } ) },
            { "ddgiVolumeExtents", nlohmann::json::array( { aLighting.myDdgiVolumeExtents.x, aLighting.myDdgiVolumeExtents.y, aLighting.myDdgiVolumeExtents.z } ) }
        };
    }

    void LightingFromJson( const nlohmann::json& aJson, Gfx_LightingSettings& aOut ) {
        if ( aJson.contains( "cascadeCount" ) )
            aOut.myCascadeCount = static_cast< uint32_t >( std::clamp( aJson[ "cascadeCount" ].get< int >(), 1, 4 ) );
        else if ( aJson.contains( "shadowCascadeCount" ) )
            aOut.myCascadeCount = static_cast< uint32_t >( std::clamp( aJson[ "shadowCascadeCount" ].get< int >(), 1, 4 ) );
        if ( aJson.contains( "cascadeSplitLambda" ) )
            aOut.myCascadeSplitLambda = std::clamp( aJson[ "cascadeSplitLambda" ].get< float >(), 0.0f, 1.0f );
        else if ( aJson.contains( "shadowSplitLambda" ) )
            aOut.myCascadeSplitLambda = std::clamp( aJson[ "shadowSplitLambda" ].get< float >(), 0.0f, 1.0f );
        if ( aJson.contains( "cascadeDebugTint" ) )
            aOut.myCascadeDebugTint = std::clamp( aJson[ "cascadeDebugTint" ].get< float >(), 0.0f, 1.0f );
        if ( aJson.contains( "shadowsEnabled" ) ) {
            aOut.myShadowsEnabled = aJson[ "shadowsEnabled" ].get< bool >();
        }
        if ( aJson.contains( "shadowRecordMode" ) ) {
            aOut.myShadowRecordMode = ShadowRecordModeFromString( aJson[ "shadowRecordMode" ].get< std::string >() );
        }
        if ( aJson.contains( "shadowMaxDistance" ) ) {
            aOut.myShadowMaxDistance = std::clamp( aJson[ "shadowMaxDistance" ].get< float >(), 20.0f, 400.0f );
        }
        if ( aJson.contains( "shadowNormalBiasTexels" ) ) {
            aOut.myShadowNormalBiasTexels = std::clamp( aJson[ "shadowNormalBiasTexels" ].get< float >(), 0.0f, 4.0f );
        }
        if ( aJson.contains( "shadowCascadeFadeFraction" ) ) {
            aOut.myShadowCascadeFadeFraction = std::clamp( aJson[ "shadowCascadeFadeFraction" ].get< float >(), 0.0f, 0.25f );
        }
        if ( aJson.contains( "iblEnabled" ) ) {
            aOut.myIblEnabled = aJson[ "iblEnabled" ].get< bool >();
        }
        if ( aJson.contains( "iblIntensity" ) ) {
            aOut.myIblIntensity = aJson[ "iblIntensity" ].get< float >();
        }
        if ( aJson.contains( "specularOcclusionEnabled" ) ) {
            aOut.mySpecularOcclusionEnabled = aJson[ "specularOcclusionEnabled" ].get< bool >();
        }
        if ( aJson.contains( "ssrEnabled" ) ) {
            aOut.mySsrEnabled = aJson[ "ssrEnabled" ].get< bool >();
        }
        if ( aJson.contains( "ssrMaxRoughness" ) ) {
            aOut.mySsrMaxRoughness = aJson[ "ssrMaxRoughness" ].get< float >();
        }
        if ( aJson.contains( "ssrMaxDistance" ) ) {
            aOut.mySsrMaxDistance = aJson[ "ssrMaxDistance" ].get< float >();
        }
        if ( aJson.contains( "ssrThickness" ) ) {
            aOut.mySsrThickness = aJson[ "ssrThickness" ].get< float >();
        }
        if ( aJson.contains( "ssrMaxSteps" ) ) {
            aOut.mySsrMaxSteps = aJson[ "ssrMaxSteps" ].get< uint32_t >();
        }
        if ( aJson.contains( "ssrHistoryDepthReject" ) ) {
            aOut.mySsrHistoryDepthReject = aJson[ "ssrHistoryDepthReject" ].get< float >();
        }
        if ( aJson.contains( "ssrEdgeFadeMargin" ) ) {
            aOut.mySsrEdgeFadeMargin = aJson[ "ssrEdgeFadeMargin" ].get< float >();
        }
        if ( aJson.contains( "ssrRoughnessFadeStart" ) ) {
            aOut.mySsrRoughnessFadeStart = aJson[ "ssrRoughnessFadeStart" ].get< float >();
        }
        if ( aJson.contains( "ssrDielectricScale" ) ) {
            aOut.mySsrDielectricScale = aJson[ "ssrDielectricScale" ].get< float >();
        }
        if ( aJson.contains( "ssrMinConfidence" ) ) {
            aOut.mySsrMinConfidence = aJson[ "ssrMinConfidence" ].get< float >();
        }
        if ( aJson.contains( "specularOcclusionUseCones" ) ) {
            aOut.mySpecularOcclusionUseCones = aJson[ "specularOcclusionUseCones" ].get< bool >();
        }
        if ( aJson.contains( "localReflectionProbeEnabled" ) ) {
            aOut.myLocalReflectionProbeEnabled = aJson[ "localReflectionProbeEnabled" ].get< bool >();
        }
        if ( aJson.contains( "localProbeIntensity" ) ) {
            aOut.myLocalProbeIntensity = aJson[ "localProbeIntensity" ].get< float >();
        }
        if ( aJson.contains( "localProbeCenter" ) ) {
            aOut.myLocalProbeCenter = JsonToVec3( aJson[ "localProbeCenter" ] );
        }
        if ( aJson.contains( "localProbeExtents" ) ) {
            aOut.myLocalProbeExtents = JsonToVec3( aJson[ "localProbeExtents" ] );
        }
        if ( aJson.contains( "ddgiEnabled" ) ) {
            aOut.myDdgiEnabled = aJson[ "ddgiEnabled" ].get< bool >();
        }
        if ( aJson.contains( "ddgiAutoFitVolume" ) ) {
            aOut.myDdgiAutoFitVolume = aJson[ "ddgiAutoFitVolume" ].get< bool >();
        }
        if ( aJson.contains( "ddgiStaggeredUpdate" ) ) {
            aOut.myDdgiStaggeredUpdate = aJson[ "ddgiStaggeredUpdate" ].get< bool >();
        }
        if ( aJson.contains( "ddgiIntensity" ) ) {
            aOut.myDdgiIntensity = aJson[ "ddgiIntensity" ].get< float >();
        }
        if ( aJson.contains( "ddgiDebugOverlay" ) ) {
            aOut.myDdgiDebugOverlay = aJson[ "ddgiDebugOverlay" ].get< float >();
        }
        if ( aJson.contains( "ddgiHistoryBlend" ) ) {
            aOut.myDdgiHistoryBlend = aJson[ "ddgiHistoryBlend" ].get< float >();
        }
        if ( aJson.contains( "ddgiProbeCountX" ) ) {
            aOut.myDdgiProbeCountX = aJson[ "ddgiProbeCountX" ].get< uint32_t >();
        }
        if ( aJson.contains( "ddgiProbeCountY" ) ) {
            aOut.myDdgiProbeCountY = aJson[ "ddgiProbeCountY" ].get< uint32_t >();
        }
        if ( aJson.contains( "ddgiProbeCountZ" ) ) {
            aOut.myDdgiProbeCountZ = aJson[ "ddgiProbeCountZ" ].get< uint32_t >();
        }
        if ( aJson.contains( "ddgiUpdateBudget" ) ) {
            aOut.myDdgiUpdateBudget = aJson[ "ddgiUpdateBudget" ].get< uint32_t >();
        }
        if ( aJson.contains( "ddgiVolumeCenter" ) ) {
            aOut.myDdgiVolumeCenter = JsonToVec3( aJson[ "ddgiVolumeCenter" ] );
        }
        if ( aJson.contains( "ddgiVolumeExtents" ) ) {
            aOut.myDdgiVolumeExtents = JsonToVec3( aJson[ "ddgiVolumeExtents" ] );
        }
    }

    nlohmann::json AoToJson( const Gfx_AoSettings& aAo ) {
        return nlohmann::json{ { "method", AoMethodToString( aAo.myMethod ) },
                               { "enabled", aAo.myEnabled },
                               { "radius", aAo.myRadius },
                               { "bias", aAo.myBias },
                               { "intensity", aAo.myIntensity },
                               { "power", aAo.myPower },
                               { "hbaoDirections", aAo.myHbaoDirections },
                               { "hbaoSteps", aAo.myHbaoSteps },
                               { "gtaoSlices", aAo.myGtaoSlices },
                               { "gtaoStepsPerSlice", aAo.myGtaoStepsPerSlice },
                               { "gtaoFalloff", aAo.myGtaoFalloff },
                               { "upsampleDepthSigma", aAo.myUpsampleDepthSigma },
                               { "normalAwareRadius", aAo.myNormalAwareRadius },
                               { "temporalEnabled", aAo.myTemporalEnabled },
                               { "temporalBlend", aAo.myTemporalBlend },
                               { "contactSoftEnabled", aAo.myContactSoftEnabled },
                               { "contactSoftBlurRadius", aAo.myContactSoftBlurRadius },
                               { "contactSoftDepthSigma", aAo.myContactSoftDepthSigma },
                               { "contactSoftScale", aAo.myContactSoftScale } };
    }

    void AoFromJson( const nlohmann::json& aJson, Gfx_AoSettings& aOut ) {
        if ( aJson.contains( "method" ) ) {
            aOut.myMethod = AoMethodFromString( aJson[ "method" ].get< std::string >() );
        }
        if ( aJson.contains( "enabled" ) ) {
            aOut.myEnabled = aJson[ "enabled" ].get< bool >();
        }
        if ( aJson.contains( "radius" ) ) {
            aOut.myRadius = aJson[ "radius" ].get< float >();
        }
        if ( aJson.contains( "bias" ) ) {
            aOut.myBias = aJson[ "bias" ].get< float >();
        }
        if ( aJson.contains( "intensity" ) ) {
            aOut.myIntensity = aJson[ "intensity" ].get< float >();
        }
        if ( aJson.contains( "power" ) ) {
            aOut.myPower = aJson[ "power" ].get< float >();
        }
        if ( aJson.contains( "hbaoDirections" ) ) {
            aOut.myHbaoDirections = aJson[ "hbaoDirections" ].get< uint32_t >();
        }
        if ( aJson.contains( "hbaoSteps" ) ) {
            aOut.myHbaoSteps = aJson[ "hbaoSteps" ].get< uint32_t >();
        }
        if ( aJson.contains( "gtaoSlices" ) ) {
            aOut.myGtaoSlices = aJson[ "gtaoSlices" ].get< uint32_t >();
        }
        if ( aJson.contains( "gtaoStepsPerSlice" ) ) {
            aOut.myGtaoStepsPerSlice = aJson[ "gtaoStepsPerSlice" ].get< uint32_t >();
        }
        if ( aJson.contains( "gtaoFalloff" ) ) {
            aOut.myGtaoFalloff = aJson[ "gtaoFalloff" ].get< float >();
        }
        if ( aJson.contains( "upsampleDepthSigma" ) ) {
            aOut.myUpsampleDepthSigma = aJson[ "upsampleDepthSigma" ].get< float >();
        }
        if ( aJson.contains( "normalAwareRadius" ) ) {
            aOut.myNormalAwareRadius = aJson[ "normalAwareRadius" ].get< float >();
        }
        if ( aJson.contains( "temporalEnabled" ) ) {
            aOut.myTemporalEnabled = aJson[ "temporalEnabled" ].get< bool >();
        }
        if ( aJson.contains( "temporalBlend" ) ) {
            aOut.myTemporalBlend = aJson[ "temporalBlend" ].get< float >();
        }
        if ( aJson.contains( "contactSoftEnabled" ) ) {
            aOut.myContactSoftEnabled = aJson[ "contactSoftEnabled" ].get< bool >();
        }
        if ( aJson.contains( "contactSoftBlurRadius" ) ) {
            aOut.myContactSoftBlurRadius = aJson[ "contactSoftBlurRadius" ].get< float >();
        }
        if ( aJson.contains( "contactSoftDepthSigma" ) ) {
            aOut.myContactSoftDepthSigma = aJson[ "contactSoftDepthSigma" ].get< float >();
        }
        if ( aJson.contains( "contactSoftScale" ) ) {
            aOut.myContactSoftScale = std::clamp( aJson[ "contactSoftScale" ].get< float >(), 0.25f, 1.0f );
        }
    }

    nlohmann::json PostToJson( const Gfx_PostSettings& aPost ) {
        return nlohmann::json{ { "exposure", aPost.myExposure },
                               { "taaEnabled", aPost.myTaaEnabled },
                               { "taaBlend", aPost.myTaaBlend },
                               { "taaVarianceGamma", aPost.myTaaVarianceGamma },
                               { "taaSharpen", aPost.myTaaSharpen },
                               { "taaDebugMode", aPost.myTaaDebugMode },
                               { "taaDebugHoldFrames", aPost.myTaaDebugHoldFrames },
                               { "tonemapEnabled", aPost.myTonemapEnabled },
                               { "bloomEnabled", aPost.myBloomEnabled },
                               { "bloomThreshold", aPost.myBloomThreshold },
                               { "bloomSoftKnee", aPost.myBloomSoftKnee },
                               { "bloomIntensity", aPost.myBloomIntensity },
                               { "tonemapMode", aPost.myTonemapMode } };
    }

    void PostFromJson( const nlohmann::json& aJson, Gfx_PostSettings& aOut ) {
        if ( aJson.contains( "exposure" ) ) {
            aOut.myExposure = aJson[ "exposure" ].get< float >();
        }
        if ( aJson.contains( "taaEnabled" ) ) {
            aOut.myTaaEnabled = aJson[ "taaEnabled" ].get< bool >();
        }
        if ( aJson.contains( "taaBlend" ) ) {
            aOut.myTaaBlend = aJson[ "taaBlend" ].get< float >();
        }
        if ( aJson.contains( "taaVarianceGamma" ) ) {
            aOut.myTaaVarianceGamma = aJson[ "taaVarianceGamma" ].get< float >();
        }
        if ( aJson.contains( "taaSharpen" ) ) {
            aOut.myTaaSharpen = std::clamp( aJson[ "taaSharpen" ].get< float >(), 0.0f, 1.5f );
        }
        if ( aJson.contains( "taaDebugMode" ) ) {
            aOut.myTaaDebugMode = std::clamp( aJson[ "taaDebugMode" ].get< int >(), 0, 8 );
        }
        if ( aJson.contains( "taaDebugHoldFrames" ) ) {
            aOut.myTaaDebugHoldFrames = std::clamp( aJson[ "taaDebugHoldFrames" ].get< int >(), 1, 64 );
        }
        if ( aJson.contains( "tonemapEnabled" ) ) {
            aOut.myTonemapEnabled = aJson[ "tonemapEnabled" ].get< bool >();
        }
        if ( aJson.contains( "bloomEnabled" ) ) {
            aOut.myBloomEnabled = aJson[ "bloomEnabled" ].get< bool >();
        }
        if ( aJson.contains( "bloomThreshold" ) ) {
            aOut.myBloomThreshold = aJson[ "bloomThreshold" ].get< float >();
        }
        if ( aJson.contains( "bloomIntensity" ) ) {
            aOut.myBloomIntensity = aJson[ "bloomIntensity" ].get< float >();
        }
        if ( aJson.contains( "bloomSoftKnee" ) ) {
            aOut.myBloomSoftKnee = std::clamp( aJson[ "bloomSoftKnee" ].get< float >(), 0.0f, 1.0f );
        }
        if ( aJson.contains( "tonemapMode" ) ) {
            aOut.myTonemapMode = aJson[ "tonemapMode" ].get< int >();
        }
    }

}  // namespace

std::filesystem::path DefaultPath( const std::filesystem::path& aAssetRoot ) {
    return aAssetRoot / "Config" / "user-tuning.json";
}

Snapshot Capture( const Gpu_EnvironmentData& anEnvironment, const Gfx_LightingSettings& aLighting, const Gfx_AoSettings& anAo, const Gfx_PostSettings& aPost,
                  const Util_CameraSettings& aCamera, const ViewportToggles& aViewport ) {
    Snapshot snap{};
    snap.myAmbientColor      = anEnvironment.myAmbientColor;
    snap.mySunlightColor     = anEnvironment.mySunlightColor;
    snap.mySunlightDirection = anEnvironment.mySunlightDirection;
    snap.myLighting          = aLighting;
    snap.myAo                = anAo;
    snap.myPost              = aPost;
    snap.myCamera            = aCamera;
    snap.myViewport          = aViewport;
    return snap;
}

void Apply( const Snapshot& aSnapshot, Gpu_EnvironmentData& anEnvironment, Gfx_LightingSettings& aLighting, Gfx_AoSettings& anAo, Gfx_PostSettings& aPost,
            Util_CameraSettings& aCamera, ViewportToggles& aViewport ) {
    const float debugViewPacked       = anEnvironment.myFogDistance.w;  // session-only; owned by Render debug tab
    anEnvironment.myAmbientColor      = aSnapshot.myAmbientColor;
    anEnvironment.mySunlightColor     = aSnapshot.mySunlightColor;
    anEnvironment.mySunlightDirection = aSnapshot.mySunlightDirection;
    anEnvironment.myFogDistance.w     = debugViewPacked;

    aLighting = aSnapshot.myLighting;
    anAo      = aSnapshot.myAo;
    aPost     = aSnapshot.myPost;
    aCamera   = aSnapshot.myCamera;
    aViewport = aSnapshot.myViewport;
}

bool LoadFromFile( const std::filesystem::path& aPath, Snapshot& aOut ) {
    std::ifstream file( aPath );
    if ( !file.is_open() ) {
        return false;
    }

    nlohmann::json root;
    try {
        file >> root;
    }
    catch ( const nlohmann::json::exception& e ) {
        throw std::runtime_error( std::string( "Invalid tuning JSON: " ) + aPath.string() + " — " + e.what() );
    }

    if ( !root.contains( "version" ) || root[ "version" ].get< int >() != kTuningSchemaVersion ) {
        throw std::runtime_error( "Unsupported tuning schema in: " + aPath.string() );
    }

    if ( root.contains( "environment" ) && root[ "environment" ].is_object() ) {
        const auto& environment = root[ "environment" ];
        if ( environment.contains( "ambientColor" ) ) {
            aOut.myAmbientColor = JsonToVec4( environment[ "ambientColor" ] );
        }
        if ( environment.contains( "sunlightColor" ) ) {
            aOut.mySunlightColor = JsonToVec4( environment[ "sunlightColor" ] );
        }
        if ( environment.contains( "sunlightDirection" ) ) {
            aOut.mySunlightDirection = JsonToVec4( environment[ "sunlightDirection" ] );
        }
    }

    if ( root.contains( "lighting" ) ) {
        LightingFromJson( root[ "lighting" ], aOut.myLighting );
    }
    if ( root.contains( "ao" ) ) {
        AoFromJson( root[ "ao" ], aOut.myAo );
    }
    if ( root.contains( "post" ) ) {
        PostFromJson( root[ "post" ], aOut.myPost );
    }
    if ( root.contains( "camera" ) && root[ "camera" ].is_object() ) {
        const auto& camera = root[ "camera" ];
        if ( camera.contains( "moveSpeed" ) ) {
            aOut.myCamera.myMoveSpeed = camera[ "moveSpeed" ].get< float >();
        }
        if ( camera.contains( "mouseSensitivity" ) ) {
            aOut.myCamera.myMouseSensitivity = camera[ "mouseSensitivity" ].get< float >();
        }
    }
    if ( root.contains( "viewport" ) && root[ "viewport" ].is_object() ) {
        const auto& viewport = root[ "viewport" ];
        if ( viewport.contains( "sunGizmo" ) ) {
            aOut.myViewport.mySunGizmo = viewport[ "sunGizmo" ].get< bool >();
        }
        if ( viewport.contains( "ddgiVolumeBounds" ) ) {
            aOut.myViewport.myDdgiVolumeBounds = viewport[ "ddgiVolumeBounds" ].get< bool >();
        }
    }

    return true;
}

void SaveToFile( const std::filesystem::path& aPath, const Snapshot& aSnapshot ) {
    const nlohmann::json root = { { "version", kTuningSchemaVersion },
                                  { "environment",
                                    { { "ambientColor", Vec4ToJson( aSnapshot.myAmbientColor ) },
                                      { "sunlightColor", Vec4ToJson( aSnapshot.mySunlightColor ) },
                                      { "sunlightDirection", Vec4ToJson( aSnapshot.mySunlightDirection ) } } },
                                  { "lighting", LightingToJson( aSnapshot.myLighting ) },
                                  { "ao", AoToJson( aSnapshot.myAo ) },
                                  { "post", PostToJson( aSnapshot.myPost ) },
                                  { "camera", { { "moveSpeed", aSnapshot.myCamera.myMoveSpeed }, { "mouseSensitivity", aSnapshot.myCamera.myMouseSensitivity } } },
                                  { "viewport", { { "sunGizmo", aSnapshot.myViewport.mySunGizmo }, { "ddgiVolumeBounds", aSnapshot.myViewport.myDdgiVolumeBounds } } } };

    std::error_code ec;
    std::filesystem::create_directories( aPath.parent_path(), ec );

    std::ofstream file( aPath );
    if ( !file.is_open() ) {
        throw std::runtime_error( "Could not write tuning file: " + aPath.string() );
    }
    file << root.dump( 2 ) << '\n';
}

void ResetTuning( const Util_EngineConfig& aConfig, Gfx_LightingSettings& aLighting, Gfx_AoSettings& anAo, Gfx_PostSettings& aPost, Util_CameraSettings& aCamera,
                  ViewportToggles& aViewport ) {
    const std::filesystem::path path = aConfig.GetTuningPath();
    std::error_code             ec;
    std::filesystem::remove( path, ec );

    aLighting = aConfig.GetLightingSettings();
    anAo      = Gfx_AoSettings{};
    aPost     = Gfx_PostSettings{};
    aCamera   = Util_CameraSettings{};
    aViewport = ViewportToggles{};

    UtilLogger::Info( "CONFIG", "Reset renderer tuning (selected tuning file removed if present)." );
}

}  // namespace Util_TuningPrefs
