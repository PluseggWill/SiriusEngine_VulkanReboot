#include "Vk_ScenePasses.h"

#include "../Gfx/Gfx_FrameDebugToggles.h"
#include "../Gfx/Gfx_SceneDrawRecord.h"
#include "../Gfx/Lighting/Gfx_LightingMath.h"

#include "../Util/Util_Logger.h"

#include "Vk_Bindless.h"

#include "Vk_ClusterBuildPass.h"
#include "Vk_DeferredLightingPass.h"
#include "Vk_FrameCmd.h"
#include "Vk_FrameUniformUploader.h"
#include "Vk_GBufferPass.h"
#include "Vk_Renderer.h"
#include "Vk_RendererContexts.h"
#include "Vk_RhiBackend.h"

#include "Vk_PostProcessPass.h"

#include "Vk_ShadowMapPass.h"

#include "Vk_DescriptorPolicy.h"

#include "../Gfx/Gfx_RenderPacket.h"

#include <array>
#include <vector>

// POLICY_BINDLESS (Option A): record keyed by Vk_RenderMaterialPath.

// Maint M1/M8: Docs/Archived/plans/shader-bindless-policy_Plan.md §Maintenance contract.

namespace {

struct AdoptedDrawScope {
    Rhi_Device*                                         device = nullptr;
    std::vector< Gfx_SceneDrawRecord::MeshBinding >     meshes;
    std::vector< Gfx_SceneDrawRecord::MaterialBinding > materials;
    Rhi_PipelineLayout                                  layout{};
    Rhi_DescriptorSet                                   objectSet{};
    Rhi_DescriptorSet                                   bindlessMaterialSet{};
    Rhi_Buffer                                          indirectBuffer{};

    ~AdoptedDrawScope() {
        Release();
    }

    void Release() {
        if ( device == nullptr ) {
            return;
        }
        for ( auto& material : materials ) {
            if ( material.myPipeline ) {
                Rhi::DeviceDestroyPipeline( *device, material.myPipeline );
            }
            if ( material.myDescriptorSet ) {
                Rhi::DeviceDestroyDescriptorSet( *device, material.myDescriptorSet );
            }
        }
        for ( auto& mesh : meshes ) {
            if ( mesh.myVertexBuffer ) {
                Rhi::DeviceDestroyBuffer( *device, mesh.myVertexBuffer );
            }
            if ( mesh.myIndexBuffer ) {
                Rhi::DeviceDestroyBuffer( *device, mesh.myIndexBuffer );
            }
        }
        if ( indirectBuffer ) {
            Rhi::DeviceDestroyBuffer( *device, indirectBuffer );
        }
        if ( bindlessMaterialSet ) {
            Rhi::DeviceDestroyDescriptorSet( *device, bindlessMaterialSet );
        }
        if ( objectSet ) {
            Rhi::DeviceDestroyDescriptorSet( *device, objectSet );
        }
        if ( layout ) {
            Rhi::DeviceDestroyPipelineLayout( *device, layout );
        }
        device = nullptr;
    }
};

Gfx_SceneDrawRecord::Viewport ToGfxViewport( const VkViewport& aViewport ) {
    return { aViewport.x, aViewport.y, aViewport.width, aViewport.height, aViewport.minDepth, aViewport.maxDepth };
}

Gfx_SceneDrawRecord::Scissor ToGfxScissor( const VkRect2D& aScissor ) {
    return { aScissor.offset.x, aScissor.offset.y, aScissor.extent.width, aScissor.extent.height };
}

void ApplyRecordStats( Vk_Renderer& aCore, const Gfx_SceneDrawRecord::RecordStats& aStats ) {
    aCore.myFrameStats.myPipelineBinds += aStats.myPipelineBinds;
    aCore.myFrameStats.myMaterialSetBinds += aStats.myMaterialSetBinds;
    aCore.myFrameStats.myDrawCalls += aStats.myDrawCalls;
}

Rhi_Pipeline AdoptPipelineOrNull( Rhi_Device& aDevice, VkPipeline aPipeline ) {
    return aPipeline != VK_NULL_HANDLE ? RhiVulkan::PipelineAdopt( aDevice, aPipeline ) : Rhi_Pipeline{};
}

void DestroyAdoptedPipeline( Rhi_Device& aDevice, Rhi_Pipeline& aPipeline ) {
    if ( aPipeline ) {
        Rhi::DeviceDestroyPipeline( aDevice, aPipeline );
    }
}

bool BuildAdoptedDrawScope( Vk_Renderer& aCore, VkBuffer aIndirectBuffer, Vk_RenderMaterialPath aMaterialPath, bool aUseGpuCullIndirect, bool aUseLegacyDirectDraw,
                            bool aEmitDebugLabels, AdoptedDrawScope& aOut ) {
    if ( !aCore.myGfxRhiDevice || aIndirectBuffer == VK_NULL_HANDLE ) {
        return false;
    }
    Rhi_Device& device = aCore.myGfxRhiDevice;
    aOut.device        = &device;

    const bool bindless = aMaterialPath == Vk_RenderMaterialPath::Bindless;
    aOut.layout         = RhiVulkan::PipelineLayoutAdopt( device, bindless ? aCore.mySceneGpuCtx.myBindlessPipelineLayout : aCore.mySceneGpuCtx.myPipelineLayout );
    aOut.objectSet      = RhiVulkan::DescriptorSetAdopt( device, aCore.myFrameCtx.myFrameDatas[ aCore.myFrameCtx.myCurrentFrame ].myObjectDescriptor );
    aOut.indirectBuffer = RhiVulkan::BufferAdopt( device, aIndirectBuffer );
    if ( bindless ) {
        aOut.bindlessMaterialSet = RhiVulkan::DescriptorSetAdopt( device, aCore.mySceneGpuCtx.myBindlessDescriptorSet );
    }
    if ( !aOut.layout || !aOut.objectSet || !aOut.indirectBuffer || ( bindless && !aOut.bindlessMaterialSet ) ) {
        return false;
    }

    const uint32_t meshCount = static_cast< uint32_t >( aCore.mySceneGpuCtx.myResourceTables.GetMeshCount() );
    aOut.meshes.resize( meshCount );
    for ( uint32_t meshId = 0; meshId < meshCount; ++meshId ) {
        const Vk_MeshResource& mesh          = aCore.mySceneGpuCtx.myResourceTables.GetMesh( meshId );
        aOut.meshes[ meshId ].myVertexBuffer = RhiVulkan::BufferAdopt( device, mesh.myVertexBuffer.myBuffer );
        aOut.meshes[ meshId ].myIndexBuffer  = RhiVulkan::BufferAdopt( device, mesh.myIndexBuffer.myBuffer );
        aOut.meshes[ meshId ].myIndexCount   = mesh.myIndexCount;
    }

    if ( !bindless ) {
        const uint32_t materialCount = static_cast< uint32_t >( aCore.mySceneGpuCtx.myResourceTables.GetMaterialCount() );
        aOut.materials.resize( materialCount );
        for ( uint32_t materialId = 0; materialId < materialCount; ++materialId ) {
            const Vk_MaterialResource& material     = aCore.mySceneGpuCtx.myResourceTables.GetMaterial( materialId );
            aOut.materials[ materialId ].myPipeline = RhiVulkan::PipelineAdopt( device, material.myPipeline );
            if ( materialId < aCore.mySceneGpuCtx.myMaterialDescriptorSets.size() ) {
                aOut.materials[ materialId ].myDescriptorSet = RhiVulkan::DescriptorSetAdopt( device, aCore.mySceneGpuCtx.myMaterialDescriptorSets[ materialId ] );
            }
        }
    }

    ( void )aUseGpuCullIndirect;
    ( void )aUseLegacyDirectDraw;
    ( void )aEmitDebugLabels;
    return true;
}

Gfx_SceneDrawRecord::DrawResources MakeDrawResources( AdoptedDrawScope& aScope, Vk_RenderMaterialPath aMaterialPath, bool aUseGpuCullIndirect, bool aUseLegacyDirectDraw,
                                                      bool aEmitDebugLabels, uint32_t aDrawBufferBaseIndex ) {
    Gfx_SceneDrawRecord::DrawResources resources{};
    resources.myMeshes              = aScope.meshes.data();
    resources.myMeshCount           = static_cast< uint32_t >( aScope.meshes.size() );
    resources.myMaterials           = aScope.materials.data();
    resources.myMaterialCount       = static_cast< uint32_t >( aScope.materials.size() );
    resources.myIndirectBuffer      = aScope.indirectBuffer;
    resources.myBindless            = aMaterialPath == Vk_RenderMaterialPath::Bindless;
    resources.myUseGpuCullIndirect  = aUseGpuCullIndirect;
    resources.myUseLegacyDirectDraw = aUseLegacyDirectDraw;
    resources.myEmitDebugLabels     = aEmitDebugLabels;
    resources.myDrawBufferBaseIndex = aDrawBufferBaseIndex;
    resources.mySetFrame            = VkDescriptorPolicy::kSetFrame;
    resources.mySetMaterial         = VkDescriptorPolicy::kSetMaterial;
    resources.mySetObject           = VkDescriptorPolicy::kSetObject;
    return resources;
}

}  // namespace

// CONTRACT (Stage 1 forward): one swapchain render pass, clear color+depth once.

// Sub-pass A - ForwardOpaque: myOpaquePass, depth write ON, opaque/blend-off pipeline.

// Sub-pass B - ForwardTransparent: myTransparentPass, depth test ON / write OFF, alpha blend pipeline.

// Gfx_FrameRenderPacket order is fixed; Stage 2 FG node ForwardTransparent must read depth from opaque pass.

void Vk_ScenePasses::RecordScene( Vk_RendererContexts& aContexts, const Gfx_FrameDebugToggles& aToggles, VkCommandBuffer aCommandBuffer, uint32_t anImageIndex,

                                  const std::array< VkViewport, kGfxMaxRenderViews >& aViewports,

                                  const std::array< VkRect2D, kGfxMaxRenderViews >& aScissors,

                                  const std::array< VkDescriptorSet, kGfxMaxRenderViews >& aFrameDescriptors, uint32_t aViewCount,

                                  const std::array< Gfx_FrameRenderPacket, kGfxMaxRenderViews >& aViewPackets ) {
    Vk_Renderer& aCore = aContexts.myRenderer;

    if ( Vk_GBufferPass::IsActive( aCore ) ) {
        if ( !aCore.myPasses.myGBufferState.myInitialized ) {
            Vk_GBufferPass::Init( aCore );
            Vk_ClusterBuildPass::Init( aCore );
            Vk_DeferredLightingPass::Init( aCore );
        }
        Vk_GBufferPass::RecordFrame( aCore, aToggles, aCommandBuffer, anImageIndex, aViewports, aScissors, aFrameDescriptors, aViewCount, aViewPackets );
        return;
    }

    RecordForwardLit( aCore, aToggles, aCommandBuffer, anImageIndex, aViewports, aScissors, aFrameDescriptors, aViewCount, aViewPackets );
}

void Vk_ScenePasses::RecordForwardLit( Vk_Renderer& aCore, const Gfx_FrameDebugToggles& aToggles, VkCommandBuffer aCommandBuffer, uint32_t anImageIndex,

                                       const std::array< VkViewport, kGfxMaxRenderViews >& aViewports,

                                       const std::array< VkRect2D, kGfxMaxRenderViews >& aScissors,

                                       const std::array< VkDescriptorSet, kGfxMaxRenderViews >& aFrameDescriptors, uint32_t aViewCount,

                                       const std::array< Gfx_FrameRenderPacket, kGfxMaxRenderViews >& aViewPackets ) {

    VkRenderPassBeginInfo renderPassInfo{};

    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;

    renderPassInfo.renderPass = aCore.mySwapchainCtx.myRenderPass;

    renderPassInfo.framebuffer = aCore.mySwapchainCtx.mySwapChainFrameBuffers[ anImageIndex ];

    renderPassInfo.renderArea.offset = { 0, 0 };

    renderPassInfo.renderArea.extent = aCore.mySwapchainCtx.mySwapChainExtent;

    std::array< VkClearValue, 2 > clearValues{};

    clearValues[ 0 ].color = { { 0.0f, 0.0f, 0.0f, 1.0f } };

    clearValues[ 1 ].depthStencil = { 1.0f, 0 };

    renderPassInfo.clearValueCount = static_cast< uint32_t >( clearValues.size() );

    renderPassInfo.pClearValues = clearValues.data();

    const bool legacyDirectDraw = aToggles.myLegacyDirectDraw;
    const bool gpuCullRecord    = aToggles.myGpuCullEnabled && !legacyDirectDraw;
    const bool emitDebugLabels  = aCore.AreCommandDebugLabelsEnabled();

    constexpr uint32_t           shadowViewIndex = 0;
    const Gfx_FrameRenderPacket* shadowPacket    = shadowViewIndex < aViewCount ? &aViewPackets[ shadowViewIndex ] : nullptr;
    const glm::vec3              sunDir          = glm::normalize( glm::vec3( aCore.myEnvironmentData.mySunlightDirection ) );
    const bool                   recordShadowPass =
        aCore.myPasses.myShadowMapState.myInitialized && Gfx_LightingMath::Gfx_ShouldCompareDirectionalShadows( aCore.myLightingSettings.myShadowsEnabled, sunDir );
    if ( recordShadowPass ) {
        if ( shadowPacket != nullptr && !shadowPacket->myShadowCasterPass.myDraws.empty() ) {
            Vk_ShadowMapPass::RecordDraw( aCore, aCommandBuffer, shadowPacket->myShadowCasterPass, emitDebugLabels );
        }
        else {
            Vk_ShadowMapPass::RecordDraw( aCore, aCommandBuffer, Gfx_PassDrawPacket{}, emitDebugLabels );
        }
    }
    else {
        Vk_FrameUniformUploader::UpdateLightingGlobalsFromScene( aCore, aCore.myFrameCtx.myCurrentFrame );
    }
    // The forward descriptor still references the depth array when shadows start disabled.
    Vk_ShadowMapPass::CmdBarrierForDeferredRead( aCore, aCommandBuffer );

    vkCmdBeginRenderPass( aCommandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE );

    static bool sPacketPathLoggedOnce = false;

    static bool sPacketSkipLoggedOnce = false;

    static bool sIndirectPathLoggedOnce = false;

    static bool sGpuIndirectPathLoggedOnce = false;

    const Vk_RenderMaterialPath materialPath = aCore.myRhi.myDeviceCtx.myMaterialPath;

    const bool bindless = materialPath == Vk_RenderMaterialPath::Bindless;

    Vk_FrameData&  frame          = aCore.myFrameCtx.myFrameDatas[ aCore.myFrameCtx.myCurrentFrame ];
    const VkBuffer indirectBuffer = gpuCullRecord ? frame.myGpuCullIndirectBuffer.myBuffer : frame.myDrawIndirectBuffer.myBuffer;

    AdoptedDrawScope drawScope{};
    if ( !BuildAdoptedDrawScope( aCore, indirectBuffer, materialPath, gpuCullRecord, legacyDirectDraw, emitDebugLabels, drawScope ) ) {
        UtilLogger::Warn( "RENDER", "Scene draw record skipped: failed to adopt draw resources." );
        vkCmdEndRenderPass( aCommandBuffer );
        return;
    }

    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        vkCmdEndRenderPass( aCommandBuffer );
        return;
    }

    for ( uint32_t viewIndex = 0; viewIndex < aViewCount; ++viewIndex ) {

        const Gfx_FrameRenderPacket& packet   = aViewPackets[ viewIndex ];
        Rhi_DescriptorSet            frameSet = RhiVulkan::DescriptorSetAdopt( aCore.myGfxRhiDevice, aFrameDescriptors[ viewIndex ] );
        if ( !frameSet ) {
            if ( !sPacketSkipLoggedOnce ) {
                UtilLogger::Warn( "RENDER", "Packet skipped: failed to adopt frame descriptor set." );
                sPacketSkipLoggedOnce = true;
            }
            continue;
        }

        Rhi_Pipeline opaquePipeline      = AdoptPipelineOrNull( aCore.myGfxRhiDevice, bindless ? aCore.mySceneGpuCtx.myBasicPipelineBindless : VK_NULL_HANDLE );
        Rhi_Pipeline transparentPipeline = AdoptPipelineOrNull( aCore.myGfxRhiDevice, bindless ? aCore.mySceneGpuCtx.myTransparentPipelineBindless : VK_NULL_HANDLE );

        Gfx_SceneDrawRecord::ViewRecordDesc desc{};
        desc.myPacket                  = &packet;
        desc.myViewport                = ToGfxViewport( aViewports[ viewIndex ] );
        desc.myScissor                 = ToGfxScissor( aScissors[ viewIndex ] );
        desc.myBindings.myLayout       = drawScope.layout;
        desc.myBindings.myFrameSet     = frameSet;
        desc.myBindings.myMaterialSet  = drawScope.bindlessMaterialSet;
        desc.myBindings.myObjectSet    = drawScope.objectSet;
        desc.myResources               = MakeDrawResources( drawScope, materialPath, gpuCullRecord, legacyDirectDraw, emitDebugLabels, packet.myDrawBufferBaseIndex );
        desc.myPipelines.myOpaque      = opaquePipeline;
        desc.myPipelines.myTransparent = transparentPipeline;
        desc.mySkipOpaquePass          = aToggles.mySkipOpaquePass;
        desc.mySkipTransparentPass     = aToggles.mySkipTransparentPass;

        Gfx_SceneDrawRecord::RecordStats stats{};
        Gfx_SceneDrawRecord::RecordView( frameCmd.Get(), desc, stats );
        ApplyRecordStats( aCore, stats );

        DestroyAdoptedPipeline( aCore.myGfxRhiDevice, opaquePipeline );
        DestroyAdoptedPipeline( aCore.myGfxRhiDevice, transparentPipeline );
        Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, frameSet );
    }

    if ( aViewCount > 0 && !sPacketPathLoggedOnce ) {

        UtilLogger::Info( "RENDER", "Scene record switched to packet consume path." );

        sPacketPathLoggedOnce = true;
    }

    if ( aViewCount > 0 && gpuCullRecord && !sGpuIndirectPathLoggedOnce ) {

        UtilLogger::Info( "RENDER", "Scene record using GPU-filled slot indirect (EntityCull.comp → myGpuCullIndirectBuffer)." );

        sGpuIndirectPathLoggedOnce = true;
    }

    if ( aViewCount > 0 && !legacyDirectDraw && !gpuCullRecord && !sIndirectPathLoggedOnce ) {

        UtilLogger::Info( "RENDER", "Scene record using CPU-filled indirect draws (draw templates uploaded each frame)." );

        sIndirectPathLoggedOnce = true;
    }

    vkCmdEndRenderPass( aCommandBuffer );
}

void Vk_ScenePasses::RecordOpaquePacketDraws( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Gfx_PassDrawPacket& aPass, uint32_t aDrawBufferBaseIndex,
                                              VkBuffer aIndirectBuffer, bool aUseGpuCullIndirect, bool aUseLegacyDirectDraw, bool aEmitDebugLabels,
                                              VkPipeline aGBufferPipeline ) {

    const Vk_RenderMaterialPath path = aCore.myRhi.myDeviceCtx.myMaterialPath;
    AdoptedDrawScope            drawScope{};
    if ( !BuildAdoptedDrawScope( aCore, aIndirectBuffer, path, aUseGpuCullIndirect, aUseLegacyDirectDraw, aEmitDebugLabels, drawScope ) ) {
        return;
    }
    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    Rhi_Pipeline pipeline = AdoptPipelineOrNull( aCore.myGfxRhiDevice, aGBufferPipeline );

    Gfx_SceneDrawRecord::PassRecordDesc desc{};
    desc.myPass                   = &aPass;
    desc.myPassName               = "GBufferOpaque";
    desc.myBindings.myLayout      = drawScope.layout;
    desc.myBindings.myObjectSet   = drawScope.objectSet;
    desc.myBindings.myMaterialSet = drawScope.bindlessMaterialSet;
    desc.myResources              = MakeDrawResources( drawScope, path, aUseGpuCullIndirect, aUseLegacyDirectDraw, aEmitDebugLabels, aDrawBufferBaseIndex );
    desc.myPipelineOverride       = { pipeline, {} };

    Gfx_SceneDrawRecord::RecordStats stats{};
    Gfx_SceneDrawRecord::RecordPass( frameCmd.Get(), desc, stats );
    ApplyRecordStats( aCore, stats );
    DestroyAdoptedPipeline( aCore.myGfxRhiDevice, pipeline );
}

void Vk_ScenePasses::RecordTransparentPacketDraws( Vk_Renderer& aCore, VkCommandBuffer aCommandBuffer, const Gfx_PassDrawPacket& aPass, uint32_t aDrawBufferBaseIndex,
                                                   VkBuffer aIndirectBuffer, bool aUseGpuCullIndirect, bool aUseLegacyDirectDraw, bool aEmitDebugLabels ) {

    const Vk_RenderMaterialPath path = aCore.myRhi.myDeviceCtx.myMaterialPath;
    // HybridDeferred transparent pass runs inside PostProcess hybrid RP (depth LOAD from G-buffer copy).
    const bool       hybridResolve    = aCore.RenderFeatures().myHybridDeferred && Vk_PostProcessPass::HasHybridResolve( aCore );
    const VkPipeline bindlessPipeline = path == Vk_RenderMaterialPath::Bindless ? ( hybridResolve ? aCore.mySceneGpuCtx.myTransparentPipelineBindlessHybridResolve
                                                                                                  : aCore.mySceneGpuCtx.myTransparentPipelineBindless )
                                                                                : VK_NULL_HANDLE;
    const VkPipeline batchPipelineOverride =
        path != Vk_RenderMaterialPath::Bindless && hybridResolve ? aCore.mySceneGpuCtx.myTransparentPipelineHybridResolve : VK_NULL_HANDLE;
    AdoptedDrawScope drawScope{};
    if ( !BuildAdoptedDrawScope( aCore, aIndirectBuffer, path, aUseGpuCullIndirect, aUseLegacyDirectDraw, aEmitDebugLabels, drawScope ) ) {
        return;
    }
    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    Rhi_Pipeline pipeline = AdoptPipelineOrNull( aCore.myGfxRhiDevice, path == Vk_RenderMaterialPath::Bindless ? bindlessPipeline : batchPipelineOverride );

    Gfx_SceneDrawRecord::PassRecordDesc desc{};
    desc.myPass                   = &aPass;
    desc.myPassName               = "ForwardTransparent";
    desc.myBindings.myLayout      = drawScope.layout;
    desc.myBindings.myObjectSet   = drawScope.objectSet;
    desc.myBindings.myMaterialSet = drawScope.bindlessMaterialSet;
    desc.myResources              = MakeDrawResources( drawScope, path, aUseGpuCullIndirect, aUseLegacyDirectDraw, aEmitDebugLabels, aDrawBufferBaseIndex );
    desc.myPipelineOverride       = { pipeline, {} };

    Gfx_SceneDrawRecord::RecordStats stats{};
    Gfx_SceneDrawRecord::RecordPass( frameCmd.Get(), desc, stats );
    ApplyRecordStats( aCore, stats );
    DestroyAdoptedPipeline( aCore.myGfxRhiDevice, pipeline );
}

void Vk_ScenePasses::RecordHybridPiPViews( Vk_Renderer& aCore, const Gfx_FrameDebugToggles& aToggles, VkCommandBuffer aCommandBuffer,
                                           const std::array< VkViewport, kGfxMaxRenderViews >& aViewports, const std::array< VkRect2D, kGfxMaxRenderViews >& aScissors,
                                           const std::array< VkDescriptorSet, kGfxMaxRenderViews >& aFrameDescriptors, uint32_t aViewCount,
                                           const std::array< Gfx_FrameRenderPacket, kGfxMaxRenderViews >& aViewPackets ) {

    if ( aViewCount <= 1 ) {
        return;
    }

    static bool sHybridPiPLoggedOnce = false;

    const Vk_RenderMaterialPath materialPath     = aCore.myRhi.myDeviceCtx.myMaterialPath;
    const bool                  bindless         = materialPath == Vk_RenderMaterialPath::Bindless;
    const bool                  legacyDirectDraw = aToggles.myLegacyDirectDraw;
    const bool                  gpuCullRecord    = aToggles.myGpuCullEnabled && !legacyDirectDraw;
    const bool                  emitDebugLabels  = aCore.AreCommandDebugLabelsEnabled();

    Vk_FrameData&  frame          = aCore.myFrameCtx.myFrameDatas[ aCore.myFrameCtx.myCurrentFrame ];
    const VkBuffer indirectBuffer = gpuCullRecord ? frame.myGpuCullIndirectBuffer.myBuffer : frame.myDrawIndirectBuffer.myBuffer;

    const VkPipeline opaqueBindlessPipeline      = aCore.mySceneGpuCtx.myBasicPipelineBindlessHybridResolve;
    const VkPipeline opaqueBatchPipeline         = aCore.mySceneGpuCtx.myBasicPipelineHybridResolve;
    const VkPipeline transparentBindlessPipeline = aCore.mySceneGpuCtx.myTransparentPipelineBindlessHybridResolve;
    const VkPipeline transparentBatchPipeline    = aCore.mySceneGpuCtx.myTransparentPipelineHybridResolve;

    if ( ( bindless && opaqueBindlessPipeline == VK_NULL_HANDLE ) || ( !bindless && opaqueBatchPipeline == VK_NULL_HANDLE ) ) {
        static bool sHybridPiPWarnOnce = false;
        if ( !sHybridPiPWarnOnce ) {
            UtilLogger::Warn( "FG", "HybridDeferred PiP skipped: hybrid-resolve forward pipelines unavailable." );
            sHybridPiPWarnOnce = true;
        }
        return;
    }

    AdoptedDrawScope drawScope{};
    if ( !BuildAdoptedDrawScope( aCore, indirectBuffer, materialPath, gpuCullRecord, legacyDirectDraw, emitDebugLabels, drawScope ) ) {
        return;
    }
    Vk_FrameCmd::Scope frameCmd = Vk_FrameCmd::Bind( aCore, aCommandBuffer );
    if ( !frameCmd ) {
        return;
    }

    Rhi_Pipeline opaquePipeline      = AdoptPipelineOrNull( aCore.myGfxRhiDevice, bindless ? opaqueBindlessPipeline : opaqueBatchPipeline );
    Rhi_Pipeline transparentPipeline = AdoptPipelineOrNull( aCore.myGfxRhiDevice, bindless ? transparentBindlessPipeline : transparentBatchPipeline );

    for ( uint32_t viewIndex = 1; viewIndex < aViewCount; ++viewIndex ) {
        const Gfx_FrameRenderPacket& packet   = aViewPackets[ viewIndex ];
        Rhi_DescriptorSet            frameSet = RhiVulkan::DescriptorSetAdopt( aCore.myGfxRhiDevice, aFrameDescriptors[ viewIndex ] );
        if ( !frameSet ) {
            continue;
        }

        Gfx_SceneDrawRecord::ViewRecordDesc desc{};
        desc.myPacket                  = &packet;
        desc.myViewport                = ToGfxViewport( aViewports[ viewIndex ] );
        desc.myScissor                 = ToGfxScissor( aScissors[ viewIndex ] );
        desc.myBindings.myLayout       = drawScope.layout;
        desc.myBindings.myFrameSet     = frameSet;
        desc.myBindings.myMaterialSet  = drawScope.bindlessMaterialSet;
        desc.myBindings.myObjectSet    = drawScope.objectSet;
        desc.myResources               = MakeDrawResources( drawScope, materialPath, gpuCullRecord, legacyDirectDraw, emitDebugLabels, packet.myDrawBufferBaseIndex );
        desc.myPipelines.myOpaque      = opaquePipeline;
        desc.myPipelines.myTransparent = transparentPipeline;
        desc.mySkipOpaquePass          = aToggles.mySkipOpaquePass;
        desc.mySkipTransparentPass     = aToggles.mySkipTransparentPass;
        desc.myClearAttachments        = true;

        Gfx_SceneDrawRecord::RecordStats stats{};
        Gfx_SceneDrawRecord::RecordView( frameCmd.Get(), desc, stats );
        ApplyRecordStats( aCore, stats );

        Rhi::DeviceDestroyDescriptorSet( aCore.myGfxRhiDevice, frameSet );
    }

    DestroyAdoptedPipeline( aCore.myGfxRhiDevice, opaquePipeline );
    DestroyAdoptedPipeline( aCore.myGfxRhiDevice, transparentPipeline );

    if ( !sHybridPiPLoggedOnce ) {
        UtilLogger::Info( "FG", "HybridDeferred PiP: forward-lit overlay for secondary scene cameras." );
        sHybridPiPLoggedOnce = true;
    }
}

void Vk_ScenePasses::RecordImGui( Vk_RendererContexts& aContexts, VkCommandBuffer aCommandBuffer, uint32_t anImageIndex ) {
    Vk_Renderer& aCore = aContexts.myRenderer;
    aCore.myPlatformCtx.myImGuiLayer.Render( aCommandBuffer, anImageIndex, aCore.mySwapchainCtx.mySwapChainExtent );
}
