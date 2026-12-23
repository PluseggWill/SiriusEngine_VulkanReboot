#pragma once

#include <array>

#include <chrono>

#include <string>

#include <vk_mem_alloc.h>

#include "../Gfx/Culling/Gfx_Bounds.h"
#include "../Gfx/Gfx_FrameDebugToggles.h"
#include "../Gfx/Gfx_FramePrepInput.h"
#include "../Gfx/Gfx_RenderView.h"
#include "../Gfx/Lighting/Gfx_LightingGlobals.h"
#include "../Gfx/PostEffect/Gfx_AoSettings.h"
#include "../Gfx/PostEffect/Gfx_PostSettings.h"
#include "../Gfx/Scene/Gfx_SceneGpuLoadParams.h"
#include "Vk_PrimaryCameraState.h"
#include "Vk_RenderFeatures.h"

#include "../Util/Util_FrameStats.h"

#include "Vk_ActiveRenderView.h"

#include "Vk_DataStruct.h"

#include "Vk_DeviceContext.h"

#include "Vk_FrameContext.h"

#include "Vk_FrameCpuPrepResult.h"

#include "Vk_FrameResult.h"

#include "Vk_FrameDrawPrep.h"
#include "Vk_GpuProfiler.h"
#include "Vk_HybridFrameExecutor.h"
#include "Vk_PassStates.h"
#include "Vk_TemporalState.h"

#include "Vk_PlatformContext.h"

#include "../Rhi/Rhi_Handles.h"
#include "Vk_RendererContexts.h"
#include "Vk_ResourceContext.h"
#include "Vk_RhiDevice.h"

#include "Vk_SceneGpuContext.h"

#include "Vk_SwapchainContext.h"

#include <optional>

#include "Vk_FrameLimits.h"

constexpr bool FILL_MODE_LINE = false;  // debug wireframe via polygon mode

struct Vk_AllocatedImage;

struct Vk_AllocatedBuffer;

struct GLFWwindow;

struct Util_EngineConfig;
class Pf_PlatformHost;

class Vk_Renderer;

// RHI-shaped Vulkan backend: device, swapchain, pipelines, descriptors, frame sync, command record/submit.

// Peel slices read Vk_*Context members on Vk_Renderer (no friend access); orchestration stays in Vk_*Host modules.

class Vk_Renderer {

public:
    Vk_Renderer();

    ~Vk_Renderer();

    Vk_Renderer( const Vk_Renderer& ) = delete;

    Vk_Renderer& operator=( const Vk_Renderer& ) = delete;

    // Non-owning; must outlive Vk_Renderer (Application::myConfig). Call from InitApp before RenderCore reads config.
    // Snapshots init policy into RenderFeatures() so device/init paths avoid live EngineConfig policy getters.
    void BindEngineConfig( const Util_EngineConfig* aConfig );

    const Util_EngineConfig& EngineConfig() const;

    const Vk_RenderFeatures& RenderFeatures() const {
        return myRenderFeatures;
    }

    void SetSize( const uint32_t aWidth, const uint32_t aHeight );

    void SetVsync( bool aVsync );

    void Reset();

    void InitRenderDevice();

    // Application must call App_LoadSceneCpuState first and pass scene DTO from App layer.
    void LoadSceneGpuResources( const Gfx_SceneGpuLoadParams& aLoadParams );

    void UnloadSceneGpuResources();

    // S10: reload textures + material Set 1 without tearing down mesh GPU buffers / scene passes.
    void ReloadMaterialGpuResources( const Gfx_SceneDesc& aSceneDesc, const Gfx_SceneIdTables& aIdTables );

    const std::string& GetLoadedSceneLogicalPath() const;

    bool HasLoadedScene() const;

    uint16_t GetMaterialTableGeneration() const;

    Vk_DeletionQueue& GetSceneDeletionQueue() {

        return mySceneGpuCtx.mySceneDeletionQueue;
    }

    void Shutdown();

    void BeginImGuiFrame();  // after Pf_PlatformHost::BeginFrame and InputSystem::Sample.
    void OnPlatformFrameStart( std::chrono::high_resolution_clock::time_point aFrameStart, float aDeltaSeconds );

    // App owns Gfx_RenderCamera; sync matrices for AO/SSR/deferred/env eye each frame.
    void SetPrimaryCameraState( const Vk_PrimaryCameraState& aCamera ) {
        myPrimaryCamera = aCamera;
    }

    const Vk_PrimaryCameraState& GetPrimaryCameraState() const {
        return myPrimaryCamera;
    }

    void SetFrameInputSampleTime( std::chrono::high_resolution_clock::time_point aSampleTime );

    // aViews are RenderCore-resolved from App-built Gfx_ActiveRenderView data; core does not read scene JSON for PiP here.

    bool PrepareFrameCpu( const Gfx_FramePrepInput& aInput, const Gfx_FrameDebugToggles& aToggles, const std::array< Vk_ActiveRenderView, kGfxMaxRenderViews >& aViews,
                          uint32_t aViewCount, const std::array< Gfx_FrameRenderPacket, kGfxMaxRenderViews >& aViewPackets, Vk_FrameCpuPrepResult& aOut );

    Vk_FrameResult DrawFrameGpu( const Gfx_FrameDebugToggles& aToggles, Vk_FrameCpuPrepResult& aPrep );

    Gpu_EnvironmentData& GetEnvironmentData() {

        return myEnvironmentData;
    }

    Gfx_LightingSettings& GetLightingSettings() {

        return myLightingSettings;
    }

    Gfx_AoSettings& GetAoSettings() {

        return myAoSettings;
    }

    Gfx_PostSettings& GetPostSettings() {

        return myPostSettings;
    }

    void ConfigureRenderDoc( bool aEnableRenderDoc );

    void TriggerRenderDocCapture();

    bool IsRenderDocEnabled() const;

    void CmdBeginDebugLabel( VkCommandBuffer aCommandBuffer, const char* aLabelName ) const;

    void CmdEndDebugLabel( VkCommandBuffer aCommandBuffer ) const;

    // VK_EXT_debug_utils labels loaded (--renderdoc + extension); used to skip label formatting on hot path.
    bool                AreCommandDebugLabelsEnabled() const;
    Vk_RendererContexts BuildContexts();
    const std::string&  GetSceneVertShaderPath() const {
        return mySceneVertShaderPath;
    }
    const std::string& GetSceneFragShaderPath() const {
        return mySceneFragShaderPath;
    }
    const std::string& GetSceneBindlessFragShaderPath() const {
        return mySceneBindlessFragShaderPath;
    }

    void SetPlatformWindow( GLFWwindow* aWindow );
    void NotifyFramebufferResized();
    void BindPlatformHost( Pf_PlatformHost* aPlatformHost );

    Gfx_Bounds GetShadowCasterBounds() const;

    VkExtent2D GetSwapChainExtent() const {

        return mySwapchainCtx.mySwapChainExtent;
    }

    void SetEnableValidationLayers( bool aEnableValidationLayers, std::vector< const char* > someValidationLayers );

    void SetRequiredExtension( std::vector< const char* > someDeviceExtensions );

    // Loads SPIR-V from the engine asset path and creates its native module.
    // Passes that already own SPIR-V bytes should use Rhi::DeviceCreateShaderModule.
    VkShaderModule LoadShaderModule( const std::string& aShaderPath ) const;

    // Exposed for Vk_RenderDevice / Vk_SwapchainHost (replaces former friend access).

    void CreateInstance();

    void CreateSurface();
    void RecreateSurface();

    // The single native owner for Vulkan allocation, upload, copies, and image views.
    // Rendering orchestration stays on Vk_Renderer; resource mechanics do not.
    const Vk_ResourceContext& Resources() const {
        return myRhi.myResourceContext;
    }

    // Replace live resources now and destroy their old handles after every
    // already-submitted graphics command has finished using them.
    void RetireGpuResources( Vk_DeletionQueue&& someResources );

    // Blocking boundary for bulk scene teardown/rebuild. Modern devices wait
    // for the graphics completion value only; compatibility devices fall back
    // to a device-wide wait.
    void WaitForSubmittedGpuWork();

    Vk_RhiDevice& Rhi() {
        return myRhi;
    }

    const Vk_RhiDevice& Rhi() const {
        return myRhi;
    }

    void PickPhysicalDevice();

    void InitVk_QueueFamilyIndices();

    void CreateLogicalDevice();

    void CreateCommandPool();

    void InitAllocator();

    Vk_SwapChainSupportDetails QuerySwapChainSupport( VkPhysicalDevice aPhysicalDevice ) const;

    VkSurfaceFormatKHR ChooseSwapSurfaceFormat( const std::vector< VkSurfaceFormatKHR >& someAvailableFormats ) const;

    VkPresentModeKHR ChooseSwapPresentMode( const std::vector< VkPresentModeKHR >& someAvailablePresentModes ) const;

    VkExtent2D ChooseSwapExtent( const VkSurfaceCapabilitiesKHR& aCapabilities ) const;

    void RefreshMaterialPipelinesAfterSwapchainRecreate();

    void SetGraphicsDynamicState( VkCommandBuffer aCommandBuffer, const VkViewport& aViewport, const VkRect2D& aScissor ) const;

    bool myVsync = false;

    Util_FrameStats myFrameStats;

    Vk_RhiDevice myRhi;

    // Opaque Rhi view of myRhi for Gfx_*Pass record paths (non-owning wrap).
    Rhi_Device myGfxRhiDevice;

    Vk_SwapchainContext mySwapchainCtx;

    Vk_FrameContext myFrameCtx;

    // Device-lifetime timestamp queries; one independent pool per in-flight frame.
    Vk_GpuProfiler myGpuProfiler;

    Vk_SceneGpuContext mySceneGpuCtx;

    Vk_PassStates myPasses;

    Vk_TemporalState myTemporalState;

    Vk_PlatformContext myPlatformCtx;

    // Primary view matrices (synced from App-owned Gfx_RenderCamera each frame).
    Vk_PrimaryCameraState myPrimaryCamera{};

    Gpu_EnvironmentData myEnvironmentData;

    Gfx_LightingSettings myLightingSettings;

    Gfx_AoSettings myAoSettings;

    Gfx_PostSettings myPostSettings;

    Vk_AllocatedBuffer myEnvDataBuffer;

    Vk_AllocatedBuffer myLightingGlobalsBuffer;

    bool myMaterialBindLoggedOnce = false;

    bool myBindlessLoggedOnce = false;

    bool myM1PerfLoggedOnce = false;

    bool myPrepareFrameSlabOverflowLogged = false;

    bool mySceneGpuLoaded = false;

    std::string myLoadedSceneLogicalPath;
    std::string mySceneVertShaderPath;
    std::string mySceneFragShaderPath;
    std::string mySceneBindlessFragShaderPath = "VulkanDesktop/Shader_Generated/TrianglePix_Bindless.spv";

    const Gfx_SceneSoA* myBoundSceneSoA = nullptr;

    const Util_EngineConfig* myEngineConfig = nullptr;
    Vk_RenderFeatures        myRenderFeatures{};
    Pf_PlatformHost*         myPlatformHost = nullptr;  // Non-owning; bound by Application for window/surface callbacks.

private:
    uint64_t myPerfLastLoggedFrameNumber = 0;
    uint32_t myPerfActiveViewCount       = 1;

    void Clear();

    void CreateFrameData();

    void CreateInstanceSlabs();

    void CreateShadowObjectBuffers();

    void CreateDrawTemplateBuffers();

    void CreateEntityRecordBuffers();

    void CreateUniformBuffers();

    void InitImGui();

    void ShutdownImGui();

    void LogM1PerfSnapshot() const;

    size_t InstanceSlabStride() const;

    void CheckExtensionSupport() const;

    bool CheckValidationLayerSupport() const;

    bool CheckDeviceSuitable( VkPhysicalDevice aPhysicalDevice ) const;

    bool CheckExtensionSupport( VkPhysicalDevice aPhysicalDevice ) const;

    Vk_QueueFamilyIndices FindQueueFamilies( VkPhysicalDevice aPhysicalDevice ) const;
};
