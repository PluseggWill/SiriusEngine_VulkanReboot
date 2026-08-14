#include "Gfx_SceneDrawRecord.h"

#include "Gfx_FramePacketValidation.h"

#include <cstdio>

namespace Gfx_SceneDrawRecord {
namespace {

    constexpr uint32_t kDrawIndirectStrideBytes = 20u;
    constexpr size_t   kDrawDebugLabelCapacity  = 128;

    uint64_t IndirectByteOffset( uint32_t aDrawSlot ) {
        return static_cast< uint64_t >( aDrawSlot ) * kDrawIndirectStrideBytes;
    }

    uint32_t ComputeIndirectDrawSlot( bool aUseGpuCullIndirect, uint32_t aViewBaseIndex, uint32_t aPassOffset, uint32_t aDrawIndexInPass, uint32_t aEntitySlot ) {
        return aUseGpuCullIndirect ? Gfx_ComputeEntityIndirectSlot( aViewBaseIndex, aEntitySlot ) : Gfx_ComputeDrawBufferSlot( aViewBaseIndex, aPassOffset, aDrawIndexInPass );
    }

    void BeginDrawDebugLabel( Rhi_CommandList& aCmd, const char* aPassName, uint32_t aDrawLabelIndex, const Gfx_DrawInstance& aDraw ) {
        char label[ kDrawDebugLabelCapacity ];
        std::snprintf( label, sizeof( label ), "Pass=%s Draw=%u Mesh=%u Material=%u Entity=%u", aPassName != nullptr ? aPassName : "Scene", aDrawLabelIndex, aDraw.myMeshId,
                       aDraw.myMaterialId, aDraw.myEntityIndex );
        Rhi::CommandListBeginDebugLabel( aCmd, label );
    }

    bool TryGetMesh( const DrawResources& aResources, uint32_t aMeshId, MeshBinding& aOut ) {
        if ( aResources.myMeshes == nullptr || aMeshId >= aResources.myMeshCount ) {
            return false;
        }
        aOut = aResources.myMeshes[ aMeshId ];
        return static_cast< bool >( aOut.myVertexBuffer ) && static_cast< bool >( aOut.myIndexBuffer );
    }

    bool TryGetMaterial( const DrawResources& aResources, uint32_t aMaterialId, MaterialBinding& aOut ) {
        if ( aResources.myMaterials == nullptr || aMaterialId >= aResources.myMaterialCount ) {
            return false;
        }
        aOut = aResources.myMaterials[ aMaterialId ];
        return static_cast< bool >( aOut.myPipeline );
    }

    void RecordSingleIndexedDraw( Rhi_CommandList& aCmd, const FrameBindings& aBindings, const DrawResources& aResources, const Gfx_DrawInstance& aDraw,
                                  const MeshBinding& aMesh, const char* aPassName, uint32_t aDrawLabelIndex, uint64_t aIndirectOffset, RecordStats& aStats ) {
        if ( aResources.myEmitDebugLabels ) {
            BeginDrawDebugLabel( aCmd, aPassName, aDrawLabelIndex, aDraw );
        }

        Rhi::CommandListBindVertexBuffer( aCmd, 0, aMesh.myVertexBuffer, 0 );
        Rhi::CommandListBindIndexBuffer( aCmd, aMesh.myIndexBuffer, 0, Rhi_IndexType::Uint32 );

        const uint32_t dynamicOffset = aDraw.myInstanceDataOffset;
        Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aBindings.myLayout, aResources.mySetObject, aBindings.myObjectSet, &dynamicOffset, 1 );

        ++aStats.myDrawCalls;
        if ( aResources.myUseLegacyDirectDraw ) {
            Rhi::CommandListDrawIndexed( aCmd, aMesh.myIndexCount, 1, 0, 0, 0 );
        }
        else {
            Rhi::CommandListDrawIndexedIndirect( aCmd, aResources.myIndirectBuffer, aIndirectOffset, 1, kDrawIndirectStrideBytes );
        }

        if ( aResources.myEmitDebugLabels ) {
            Rhi::CommandListEndDebugLabel( aCmd );
        }
    }

    void RecordBatchPass( Rhi_CommandList& aCmd, const Gfx_PassDrawPacket& aPass, const PassRecordDesc& aDesc, RecordStats& aStats ) {
        for ( const Gfx_BatchRun& batch : aPass.myBatchRuns ) {
            if ( batch.myFirstDrawIndex >= aPass.myDraws.size() ) {
                continue;
            }
            const Gfx_DrawInstance& firstDraw = aPass.myDraws[ batch.myFirstDrawIndex ];

            MaterialBinding material{};
            if ( !TryGetMaterial( aDesc.myResources, firstDraw.myMaterialId, material ) ) {
                continue;
            }

            const Rhi_Pipeline pipeline = aDesc.myPipelineOverride.myOpaque ? aDesc.myPipelineOverride.myOpaque : material.myPipeline;
            Rhi::CommandListBindPipeline( aCmd, Rhi_PipelineBindPoint::Graphics, pipeline );
            ++aStats.myPipelineBinds;

            if ( material.myDescriptorSet ) {
                Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aDesc.myBindings.myLayout, aDesc.myResources.mySetMaterial,
                                                   material.myDescriptorSet );
                ++aStats.myMaterialSetBinds;
            }

            for ( uint32_t drawIndex = 0; drawIndex < batch.myDrawCount; ++drawIndex ) {
                const uint32_t absoluteDrawIndex = batch.myFirstDrawIndex + drawIndex;
                if ( absoluteDrawIndex >= aPass.myDraws.size() ) {
                    continue;
                }
                const Gfx_DrawInstance& draw = aPass.myDraws[ absoluteDrawIndex ];
                MeshBinding             mesh{};
                if ( !TryGetMesh( aDesc.myResources, draw.myMeshId, mesh ) ) {
                    continue;
                }

                const uint32_t drawSlot = ComputeIndirectDrawSlot( aDesc.myResources.myUseGpuCullIndirect, aDesc.myResources.myDrawBufferBaseIndex,
                                                                   aPass.myDrawBufferPassOffset, absoluteDrawIndex, draw.myEntityIndex );
                RecordSingleIndexedDraw( aCmd, aDesc.myBindings, aDesc.myResources, draw, mesh, aDesc.myPassName, absoluteDrawIndex, IndirectByteOffset( drawSlot ), aStats );
            }
        }
    }

    void RecordBindlessPass( Rhi_CommandList& aCmd, const Gfx_PassDrawPacket& aPass, const PassRecordDesc& aDesc, Rhi_Pipeline aPipeline, RecordStats& aStats ) {
        Rhi::CommandListBindPipeline( aCmd, Rhi_PipelineBindPoint::Graphics, aPipeline );
        ++aStats.myPipelineBinds;

        for ( uint32_t drawIndex = 0; drawIndex < static_cast< uint32_t >( aPass.myDraws.size() ); ++drawIndex ) {
            const Gfx_DrawInstance& draw = aPass.myDraws[ drawIndex ];
            MeshBinding             mesh{};
            if ( !TryGetMesh( aDesc.myResources, draw.myMeshId, mesh ) ) {
                continue;
            }

            const uint32_t drawSlot = ComputeIndirectDrawSlot( aDesc.myResources.myUseGpuCullIndirect, aDesc.myResources.myDrawBufferBaseIndex, aPass.myDrawBufferPassOffset,
                                                               drawIndex, draw.myEntityIndex );
            RecordSingleIndexedDraw( aCmd, aDesc.myBindings, aDesc.myResources, draw, mesh, aDesc.myPassName, drawIndex, IndirectByteOffset( drawSlot ), aStats );
        }
    }

}  // namespace

void RecordPass( Rhi_CommandList& aCmd, const PassRecordDesc& aDesc, RecordStats& aStats ) {
    if ( !Rhi::CommandListIsRecordingReady( aCmd ) || aDesc.myPass == nullptr || aDesc.myPass->myDraws.empty() ) {
        return;
    }

    if ( aDesc.myResources.myBindless ) {
        const Rhi_Pipeline pipeline = aDesc.myPipelineOverride.myOpaque;
        if ( pipeline ) {
            RecordBindlessPass( aCmd, *aDesc.myPass, aDesc, pipeline, aStats );
        }
    }
    else {
        RecordBatchPass( aCmd, *aDesc.myPass, aDesc, aStats );
    }
}

void RecordView( Rhi_CommandList& aCmd, const ViewRecordDesc& aDesc, RecordStats& aStats ) {
    if ( !Rhi::CommandListIsRecordingReady( aCmd ) || aDesc.myPacket == nullptr || !Gfx_FramePacketValidation::ValidateFramePacket( *aDesc.myPacket ) ) {
        return;
    }

    if ( aDesc.myClearAttachments ) {
        Rhi::ClearAttachment clears[ 2 ]{};
        clears[ 0 ].myValue                = Rhi::MakeClearColor( 0.05f, 0.05f, 0.08f, 1.0f );
        clears[ 0 ].myColorAttachmentIndex = 0;
        clears[ 1 ].myValue                = Rhi::MakeClearDepthStencil( 1.0f, 0 );
        const Rhi::ClearRect rect{ aDesc.myScissor.myX, aDesc.myScissor.myY, aDesc.myScissor.myWidth, aDesc.myScissor.myHeight, 0, 1 };
        Rhi::CommandListClearAttachments( aCmd, clears, 2, &rect, 1 );
    }

    Rhi::CommandListSetViewport( aCmd, Rhi::Viewport{ aDesc.myViewport.myX, aDesc.myViewport.myY, aDesc.myViewport.myWidth, aDesc.myViewport.myHeight,
                                                      aDesc.myViewport.myMinDepth, aDesc.myViewport.myMaxDepth } );
    Rhi::CommandListSetScissor( aCmd, Rhi::Scissor{ aDesc.myScissor.myX, aDesc.myScissor.myY, aDesc.myScissor.myWidth, aDesc.myScissor.myHeight } );
    Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aDesc.myBindings.myLayout, aDesc.myResources.mySetFrame, aDesc.myBindings.myFrameSet );
    if ( aDesc.myResources.myBindless && aDesc.myBindings.myMaterialSet ) {
        Rhi::CommandListBindDescriptorSet( aCmd, Rhi_PipelineBindPoint::Graphics, aDesc.myBindings.myLayout, aDesc.myResources.mySetMaterial, aDesc.myBindings.myMaterialSet );
        ++aStats.myMaterialSetBinds;
    }

    if ( !aDesc.mySkipOpaquePass ) {
        if ( aDesc.myResources.myEmitDebugLabels ) {
            Rhi::CommandListBeginDebugLabel( aCmd, aDesc.myClearAttachments ? "Pass=HybridPiP-Opaque" : "Pass=Opaque" );
        }
        PassRecordDesc passDesc{};
        passDesc.myPass             = &aDesc.myPacket->myOpaquePass;
        passDesc.myPassName         = aDesc.myClearAttachments ? "HybridPiP-Opaque" : "Opaque";
        passDesc.myBindings         = aDesc.myBindings;
        passDesc.myResources        = aDesc.myResources;
        passDesc.myPipelineOverride = { aDesc.myPipelines.myOpaque, {} };
        RecordPass( aCmd, passDesc, aStats );
        if ( aDesc.myResources.myEmitDebugLabels ) {
            Rhi::CommandListEndDebugLabel( aCmd );
        }
    }

    if ( !aDesc.mySkipTransparentPass ) {
        if ( aDesc.myResources.myEmitDebugLabels ) {
            Rhi::CommandListBeginDebugLabel( aCmd, aDesc.myClearAttachments ? "Pass=HybridPiP-Transparent" : "Pass=Transparent" );
        }
        PassRecordDesc passDesc{};
        passDesc.myPass             = &aDesc.myPacket->myTransparentPass;
        passDesc.myPassName         = aDesc.myClearAttachments ? "HybridPiP-Transparent" : "Transparent";
        passDesc.myBindings         = aDesc.myBindings;
        passDesc.myResources        = aDesc.myResources;
        passDesc.myPipelineOverride = { aDesc.myPipelines.myTransparent, {} };
        RecordPass( aCmd, passDesc, aStats );
        if ( aDesc.myResources.myEmitDebugLabels ) {
            Rhi::CommandListEndDebugLabel( aCmd );
        }
    }
}

}  // namespace Gfx_SceneDrawRecord
