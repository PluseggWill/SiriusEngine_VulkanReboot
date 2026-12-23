#pragma once

#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "Util_AssetManifest.h"
#include "Util_Logger.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Instance-based engine config: Config/engine.json + CLI overrides (CLI wins).
// Owned by Application; pass const Util_EngineConfig& (or BindEngineConfig on Vk_Renderer).
// Implementation split: Util_EngineConfig.cpp (load + getters), Util_EngineConfigJson.cpp,
// Util_EngineConfigCli.cpp; shared helpers in Util_EngineConfigInternal.h.

struct Util_EngineConfig {
    struct FeatureFlags {
        bool myDemoRotate    = false;
        bool myLodEnabled    = false;
        bool myRuntimeMipmap = false;
    };

    // Load config file + CLI; throws std::runtime_error on invalid input.
    void LoadFromArgv( int aArgc, char** aArgv );

    std::filesystem::path GetAssetRoot() const;
    std::string           GetConfigPathUsed() const;
    std::string           GetSceneLogicalPath() const;
    std::string           GetLogFilePath() const;
    std::string           GetPerfLogPath() const;
    std::filesystem::path GetTuningPath() const {
        return myAssetRoot / myTuningPath;
    }
    const std::string& GetCapturePath() const {
        return myCapturePath;
    }
    bool GetLockCamera() const {
        return myLockCamera;
    }
    float GetCameraPanPerFrame() const {
        return myCameraPanPerFrame;
    }
    uint32_t GetCaptureFrame() const {
        return myCaptureFrame;
    }
    uint32_t                          GetWindowWidth() const;
    uint32_t                          GetWindowHeight() const;
    bool                              GetVsync() const;
    UtilLogger::LogLevel              GetMinLogLevel() const;
    const FeatureFlags&               GetFeatures() const;
    Util_AssetVerifyPolicy            GetAssetVerifyPolicy() const;
    int                               GetSmokeFrameLimit() const;
    double                            GetSmokeSeconds() const;
    bool                              GetDescriptorLayoutMismatchTest() const;
    bool                              GetEnableRenderDoc() const;
    bool                              GetLegacyDirectDraw() const;
    bool                              GetGpuCullEnabled() const;
    const std::string&                GetShaderPermutationName() const;
    const std::string&                GetRenderPresetName() const;
    const Gfx_LightingSettings&       GetLightingSettings() const;
    const std::string&                GetEnvironmentPath() const;
    bool                              ResolveValidationEnabled( bool aBuildDefault ) const;
    bool                              IsValidationEnabled() const;
    const std::vector< const char* >& GetValidationLayerNames() const;
    void                              LogResolvedSummary() const;

private:
    struct CliOverrides {
        std::optional< std::string >           myAssetRoot;
        std::optional< std::filesystem::path > myConfigPath;
        std::optional< std::string >           myScene;
        std::optional< std::string >           myLogLevel;
        std::optional< bool >                  myVsync;
        std::optional< uint32_t >              myWindowWidth;
        std::optional< uint32_t >              myWindowHeight;
        std::optional< bool >                  myDemoRotate;
        std::optional< bool >                  myLodEnabled;
        std::optional< bool >                  myLegacyDirectDraw;
        std::optional< bool >                  myGpuCullEnabled;
        std::optional< bool >                  myRuntimeMipmap;
        std::optional< int >                   mySmokeFrames;
        std::optional< double >                mySmokeSeconds;
        std::optional< std::string >           myShaderPermutation;
        std::optional< std::string >           myRenderPreset;
        std::optional< std::string >           myPerfLog;
        std::optional< bool >                  myShadowsEnabled;
        std::optional< bool >                  myIblEnabled;
        std::optional< float >                 myIblIntensity;
        std::optional< bool >                  myDdgiEnabled;
        std::optional< std::string >           myEnvironment;
    };

    CliOverrides ParseCliOverrides( int aArgc, char** aArgv );
    void         ApplyJsonFile( const std::filesystem::path& aConfigPath );
    void         ApplyCliOverrides( const CliOverrides& aOverrides );
    void         ResolveActiveShaderPermutation( const CliOverrides& aOverrides );

    std::filesystem::path        myAssetRoot;
    std::string                  myConfigPathUsed;
    std::string                  mySceneLogicalPath;
    std::string                  myLogFilePath;
    std::string                  myPerfLogPath;
    bool                         myLockCamera = false;
    std::string                  myCapturePath;
    std::string                  myTuningPath        = "Config/user-tuning.json";
    float                        myCameraPanPerFrame = 0.0f;
    uint32_t                     myCaptureFrame      = 60;
    uint32_t                     myWindowWidth       = 1600;
    uint32_t                     myWindowHeight      = 1200;
    bool                         myVsync             = false;
    UtilLogger::LogLevel         myMinLogLevel       = UtilLogger::LogLevel::Info;
    FeatureFlags                 myFeatures{};
    Util_AssetVerifyPolicy       myAssetVerifyPolicy            = Util_AssetVerifyPolicy::Strict;
    int                          mySmokeFrameLimit              = 0;
    double                       mySmokeSeconds                 = 0.0;
    bool                         myDescriptorLayoutMismatchTest = false;
    bool                         myEnableRenderDoc              = false;
    bool                         myLegacyDirectDraw             = false;  // --legacy-direct-draw: vkCmdDrawIndexed fallback (M2 prep debug)
    bool                         myGpuCullEnabled               = false;  // --gpu-cull: compute frustum cull → slot indirect buffer (P3)
    std::string                  myShaderPermutationName        = "lit";
    std::string                  myRenderPresetName;
    std::optional< std::string > myConfigShaderPermutation;
    std::optional< std::string > myConfigRenderPreset;
    std::optional< bool >        myCliValidationOverride;
    std::optional< bool >        myConfigValidation;
    mutable bool                 myValidationResolved = false;
    mutable bool                 myValidationEnabled  = false;
    Gfx_LightingSettings         myLightingSettings{};
    std::string                  myEnvironmentPath = "Data/Environments/default";
    std::vector< const char* >   myValidationLayers{ "VK_LAYER_KHRONOS_validation" };
};

// Early CLI (--help) without constructing config.
namespace UtilEngineConfig {
bool TryEarlyExitFromCli( int aArgc, char** aArgv );
void PrintUsage( const char* aProgramName );
}  // namespace UtilEngineConfig
