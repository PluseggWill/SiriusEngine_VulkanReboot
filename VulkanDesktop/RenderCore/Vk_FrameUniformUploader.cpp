#include "Vk_FrameUniformUploader.h"

#include "Vk_ActiveRenderView.h"
#include "Vk_Renderer.h"

#include "Vk_IblResources.h"
#include "Vk_ShadowMapPass.h"

#include "../Gfx/Lighting/Gfx_LightingGlobals.h"

#include "../Gfx/Lighting/Gfx_LightingMath.h"
#include "../Gfx/Shadow/Gfx_ShadowMapPass.h"

#include <cstring>

#include <glm/glm.hpp>

Gfx_LightingMath::Gfx_CsmParams Vk_FrameUniformUploader::BuildCsmParams( const Vk_Renderer& aCore ) {
    Gfx_LightingMath::Gfx_CsmParams params{};
    params.myCascadeCount = std::clamp( aCore.myLightingSettings.myCascadeCount, 1u, Gfx_ShadowMapPass::kMaxCascades );
    // Match shadow depth array layers (ImGui count can exceed resources until recreate exists).
    if ( aCore.myPasses.myShadowMapState.myInitialized && aCore.myPasses.myShadowMapState.myGfx.myCascadeCount > 0u ) {
        params.myCascadeCount = std::min( params.myCascadeCount, aCore.myPasses.myShadowMapState.myGfx.myCascadeCount );
    }
    params.mySplitLambda         = aCore.myLightingSettings.myCascadeSplitLambda;
    params.myCascadeFadeFraction = aCore.myLightingSettings.myShadowCascadeFadeFraction;
    params.myNearPlane           = std::max( 0.01f, aCore.myPrimaryCamera.myNear );
    params.myFarPlane            = std::max( params.myNearPlane + 0.01f, std::min( aCore.myPrimaryCamera.myFar, aCore.myLightingSettings.myShadowMaxDistance ) );
    params.myFovDegrees          = std::max( 1.0f, aCore.myPrimaryCamera.myFov );
    params.myAspect              = std::max( 1e-4f, aCore.myPrimaryCamera.myAspect );
    return params;
}

void Vk_FrameUniformUploader::UpdateForView( const Vk_Renderer& aCore, uint32_t aCurrentFrame, uint32_t aViewIndex, const Vk_ActiveRenderView& aView ) {

    Gpu_CameraData cam{};

    cam.view = aView.myCameraView;

    cam.proj         = aView.myCameraProj;
    cam.currViewProj = aView.myCameraProj * aView.myCameraView;
    if ( aViewIndex == 0 ) {
        cam.prevViewProj = aCore.myTemporalState.myPrevViewProj;
        cam.temporalJitterAndFlags =
            glm::vec4( aCore.myTemporalState.myJitterPixel.x, aCore.myTemporalState.myJitterPixel.y, aCore.myTemporalState.myHistoryValid ? 1.0f : 0.0f, 0.0f );
    }
    else {
        cam.prevViewProj           = cam.currViewProj;
        cam.temporalJitterAndFlags = glm::vec4( 0.0f );
    }

    void* data = nullptr;

    vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.myFrameCtx.myFrameDatas[ aCurrentFrame ].myCameraBuffer.myAllocation, &data );

    const size_t cameraStride = aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_CameraData ) );

    memcpy( static_cast< char* >( data ) + cameraStride * aViewIndex, &cam, sizeof( cam ) );

    vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.myFrameCtx.myFrameDatas[ aCurrentFrame ].myCameraBuffer.myAllocation );
}

void Vk_FrameUniformUploader::UpdateEnvironment( const Vk_Renderer& aCore, uint32_t aCurrentFrame ) {

    Gpu_EnvironmentData env = aCore.myEnvironmentData;

    const glm::vec3 sunDir = glm::vec3( env.mySunlightDirection );

    if ( glm::dot( sunDir, sunDir ) > 0.0001f ) {

        env.mySunlightDirection = glm::vec4( glm::normalize( sunDir ), 0.0f );
    }

    env.myViewWorldPos = glm::vec4( aCore.myPrimaryCamera.myEye, 1.0f );

    char* mapGpuEnvData = nullptr;

    vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.myEnvDataBuffer.myAllocation, ( void** )&mapGpuEnvData );

    mapGpuEnvData += aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_EnvironmentData ) ) * aCurrentFrame;

    memcpy( mapGpuEnvData, &env, sizeof( Gpu_EnvironmentData ) );

    vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.myEnvDataBuffer.myAllocation );
}

void Vk_FrameUniformUploader::UpdateLightingGlobals( const Vk_Renderer& aCore, uint32_t aCurrentFrame, const Gfx_LightingMath::Gfx_CsmSetup& aCsmSetup ) {

    const float prefilterMaxMip = aCore.myPasses.myIblResourcesState.myInitialized ? aCore.myPasses.myIblResourcesState.myPrefilterMaxMipLevel : 0.0f;

    const glm::vec3 sunDir = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );

    Gpu_LightingGlobals globals = Gfx_BuildLightingGlobals( aCore.myLightingSettings, aCsmSetup, prefilterMaxMip, sunDir );

    char* mapData = nullptr;

    vmaMapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.myLightingGlobalsBuffer.myAllocation, ( void** )&mapData );

    mapData += aCore.Rhi().PadUniformBufferSize( sizeof( Gpu_LightingGlobals ) ) * aCurrentFrame;

    memcpy( mapData, &globals, sizeof( Gpu_LightingGlobals ) );

    vmaUnmapMemory( aCore.myRhi.myDeviceCtx.myAllocator, aCore.myLightingGlobalsBuffer.myAllocation );
}

void Vk_FrameUniformUploader::UpdateLightingGlobalsFromScene( const Vk_Renderer& aCore, uint32_t aCurrentFrame ) {

    const glm::vec3 sunDir = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );

    const Gfx_Bounds sceneBounds = aCore.GetShadowCasterBounds();

    const auto csmParams = BuildCsmParams( aCore );
    const auto csmSetup  = Gfx_LightingMath::Gfx_ComputeCsmSetup( sunDir, sceneBounds, aCore.myPrimaryCamera.myEye, aCore.myPrimaryCamera.myView, csmParams,
                                                                  aCore.myPasses.myShadowMapState.myMapSizeActual );

    UpdateLightingGlobals( aCore, aCurrentFrame, csmSetup );
}
