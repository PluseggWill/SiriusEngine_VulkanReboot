#include "Gfx_DdgiPass.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace Gfx_DdgiPass {
namespace {
    void TransitionTexture( Rhi_CommandList& aCommandList, Rhi_Texture tex, Rhi_ImageLayout oldLayout, Rhi_ImageLayout newLayout, Rhi_Access src, Rhi_Access dst,
                            Rhi_PipelineStage from, Rhi_PipelineStage to ) {
        Rhi::ImageBarrier barrier{};
        barrier.myTexture   = tex;
        barrier.myOldLayout = oldLayout;
        barrier.myNewLayout = newLayout;
        barrier.mySrcAccess = src;
        barrier.myDstAccess = dst;
        barrier.mySrcStage  = from;
        barrier.myDstStage  = to;
        Rhi::CommandListPipelineBarrier( aCommandList, &barrier, 1 );
    }

    bool CreateComputePipeline( Rhi_Device& aDevice, const std::vector< Rhi::DescriptorSetLayoutBinding >& bindings, uint32_t pushSize, const void* code, size_t bytes,
                                Rhi_DescriptorSetLayout& set, Rhi_PipelineLayout& layout, Rhi_Pipeline& pipeline ) {
        Rhi::DescriptorSetLayoutDesc sd{};
        sd.myBindings     = bindings.data();
        sd.myBindingCount = static_cast< uint32_t >( bindings.size() );
        set               = Rhi::DeviceCreateDescriptorSetLayout( aDevice, sd );
        if ( !set ) {
            return false;
        }
        Rhi::PushConstantRangeDesc push{};
        push.myStages    = Rhi_ShaderStage::Compute;
        push.mySizeBytes = pushSize;
        Rhi::PipelineLayoutDesc ld{};
        ld.mySetLayouts     = &set;
        ld.mySetLayoutCount = 1;
        ld.myPushRanges     = &push;
        ld.myPushRangeCount = 1;
        layout              = Rhi::DeviceCreatePipelineLayout( aDevice, ld );
        if ( !layout ) {
            return false;
        }
        auto shader = Rhi::DeviceCreateShaderModule( aDevice, code, bytes );
        if ( !shader ) {
            return false;
        }
        Rhi::ComputePipelineDesc pd{};
        pd.myShader = shader;
        pd.myLayout = layout;
        pipeline    = Rhi::DeviceCreateComputePipeline( aDevice, pd );
        Rhi::DeviceDestroyShaderModule( aDevice, shader );
        return bool( pipeline );
    }

    Rhi_DescriptorPool CreateDescriptorPool( Rhi_Device& aDevice, uint32_t sets, const std::vector< Rhi::DescriptorPoolSize >& sizes ) {
        Rhi::DescriptorPoolDesc desc{};
        desc.myMaxSets       = sets;
        desc.myPoolSizes     = sizes.data();
        desc.myPoolSizeCount = static_cast< uint32_t >( sizes.size() );
        return Rhi::DeviceCreateDescriptorPool( aDevice, desc );
    }

    Rhi_Texture CreateAtlasTexture( Rhi_Device& aDevice, uint32_t widthPixels, uint32_t heightPixels, Rhi_Format format, bool clear ) {
        Rhi::TextureDesc desc{};
        desc.myWidth  = widthPixels;
        desc.myHeight = heightPixels;
        desc.myFormat = format;
        desc.myUsage  = Rhi_ImageUsage::Storage | Rhi_ImageUsage::Sampled | Rhi_ImageUsage::TransferSrc | Rhi_ImageUsage::TransferDst;
        auto tex      = Rhi::DeviceCreateTexture( aDevice, desc );
        if ( !tex ) {
            return {};
        }
        if ( clear ) {
            std::vector< uint16_t > pixels( size_t( widthPixels ) * heightPixels * ( format == Rhi_Format::RGBA16_Sfloat ? 4 : 2 ), 0 );
            if ( !Rhi::DeviceUploadTexture2D( aDevice, tex, pixels.data(), pixels.size() * sizeof( uint16_t ), widthPixels, heightPixels ) ) {
                Rhi::DeviceDestroyTexture( aDevice, tex );
                return {};
            }
        }
        return tex;
    }

    Rhi_Buffer UploadStorageBuffer( Rhi_Device& aDevice, const void* data, size_t size, size_t minimum ) {
        Rhi::BufferDesc desc{};
        desc.mySizeBytes = std::max( size, minimum );
        desc.myUsage     = Rhi_BufferUsage::Storage;
        desc.myMemory    = Rhi_MemoryUsage::CpuToGpu;
        auto buffer      = Rhi::DeviceCreateBuffer( aDevice, desc );
        if ( !buffer ) {
            return {};
        }
        auto mapped = Rhi::DeviceMapBuffer( aDevice, buffer );
        if ( !mapped ) {
            Rhi::DeviceDestroyBuffer( aDevice, buffer );
            return {};
        }
        std::memset( mapped, 0, size_t( desc.mySizeBytes ) );
        if ( size )
            std::memcpy( mapped, data, size );
        Rhi::DeviceUnmapBuffer( aDevice, buffer );
        return buffer;
    }

    void DestroySceneResources( Rhi_Device& aDevice, PassState& aState ) {
        Rhi::DeviceDestroyDescriptorPool( aDevice, aState.myBakePool );
        aState.myMaterialBakes.clear();
        Rhi::DeviceDestroyTexture( aDevice, aState.myDiffuseAtlas );
        Rhi::DeviceDestroyTexture( aDevice, aState.myEmissionAtlas );
        Rhi::DeviceDestroyBuffer( aDevice, aState.myNodes );
        Rhi::DeviceDestroyBuffer( aDevice, aState.myMaterialIds );
        Rhi::DeviceDestroyBuffer( aDevice, aState.myMaterials );
        for ( auto& buffer : aState.myTriangles ) {
            Rhi::DeviceDestroyBuffer( aDevice, buffer );
        }
        aState.mySceneReady     = false;
        aState.myMaterialsBaked = false;
    }

    // Copy before dispatch: every probe reads one immutable previous-frame field.
    // Reading neighbors from the writable atlas would race between workgroups.
    void CopyProbeHistory( Rhi_CommandList& aCommandList, Rhi_Texture current, Rhi_Texture previous, uint32_t widthPixels, uint32_t heightPixels ) {
        const auto readers = Rhi_PipelineStage::FragmentShader | Rhi_PipelineStage::ComputeShader;
        TransitionTexture( aCommandList, current, Rhi_ImageLayout::ShaderReadOnly, Rhi_ImageLayout::TransferSrc, Rhi_Access::ShaderRead | Rhi_Access::TransferWrite,
                           Rhi_Access::TransferRead, readers | Rhi_PipelineStage::Transfer, Rhi_PipelineStage::Transfer );
        TransitionTexture( aCommandList, previous, Rhi_ImageLayout::ShaderReadOnly, Rhi_ImageLayout::TransferDst, Rhi_Access::ShaderRead | Rhi_Access::TransferWrite,
                           Rhi_Access::TransferWrite, Rhi_PipelineStage::ComputeShader | Rhi_PipelineStage::Transfer, Rhi_PipelineStage::Transfer );
        Rhi::ImageCopy copy{};
        copy.mySrc    = current;
        copy.myDst    = previous;
        copy.myWidth  = widthPixels;
        copy.myHeight = heightPixels;
        Rhi::CommandListCopyImage( aCommandList, copy );
        TransitionTexture( aCommandList, current, Rhi_ImageLayout::TransferSrc, Rhi_ImageLayout::General, Rhi_Access::TransferRead,
                           Rhi_Access::ShaderRead | Rhi_Access::ShaderWrite, Rhi_PipelineStage::Transfer, Rhi_PipelineStage::ComputeShader );
        TransitionTexture( aCommandList, previous, Rhi_ImageLayout::TransferDst, Rhi_ImageLayout::ShaderReadOnly, Rhi_Access::TransferWrite, Rhi_Access::ShaderRead,
                           Rhi_PipelineStage::Transfer, Rhi_PipelineStage::ComputeShader );
    }
    bool UploadWorldGeometry( Rhi_Device& aDevice, const Gfx_DdgiScene& aScene, PassState& aState ) {
        // Storage bindings must be valid even for an empty world/page. The empty
        // node escapes to index one immediately; it cannot loop on itself.
        Gpu_DdgiNode emptyNode{};
        emptyNode.myMax.w      = glm::uintBitsToFloat( 1u );
        const void*  nodeData  = aScene.myNodes.empty() ? &emptyNode : aScene.myNodes.data();
        const size_t nodeBytes = aScene.myNodes.empty() ? sizeof( emptyNode ) : aScene.myNodes.size() * sizeof( Gpu_DdgiNode );
        aState.myNodes         = UploadStorageBuffer( aDevice, nodeData, nodeBytes, sizeof( Gpu_DdgiNode ) );
        aState.myMaterialIds   = UploadStorageBuffer( aDevice, aScene.myMaterialIds.data(), aScene.myMaterialIds.size() * sizeof( uint32_t ), sizeof( uint32_t ) );

        for ( uint32_t page = 0; page < kDdgiTrianglePages; ++page ) {
            const size_t firstTriangle = size_t( page ) * kDdgiTrianglePageSize;
            const size_t triangleCount =
                firstTriangle < aScene.myTriangles.size() ? std::min( size_t( kDdgiTrianglePageSize ), aScene.myTriangles.size() - firstTriangle ) : 0;
            const void* triangleData   = triangleCount ? aScene.myTriangles.data() + firstTriangle : nullptr;
            aState.myTriangles[ page ] = UploadStorageBuffer( aDevice, triangleData, triangleCount * sizeof( Gpu_DdgiTriangle ), sizeof( Gpu_DdgiTriangle ) );
            if ( !aState.myTriangles[ page ] ) {
                return false;
            }
        }
        return aState.myNodes && aState.myMaterialIds;
    }

    bool CreateMaterialBake( Rhi_Device& aDevice, const MaterialInput& aMaterial, uint32_t aMaterialId, PassState& aState ) {
        MaterialBake bake{};
        bake.mySet = Rhi::DeviceAllocateDescriptorSet( aDevice, aState.myBakePool, aState.myBakeSetLayout );
        if ( !bake.mySet || !aMaterial.myBaseColor ) {
            return false;
        }

        bake.myPush.baseColor = aMaterial.myParams.myBaseColorFactor;
        bake.myPush.emissive  = aMaterial.myParams.myChannels.myEmissiveFactor;
        bake.myPush.surface   = glm::vec4( aMaterial.myParams.myMetallic, aMaterial.myParams.myAlpha, aMaterial.myOrm ? 1 : 0, aMaterial.myEmission ? 1 : 0 );
        bake.myPush.tile      = glm::uvec4( aMaterialId, kDdgiMaterialColumns, kDdgiMaterialTile, kDdgiMaterialResolution );

        // Optional maps still receive valid views; push flags prevent sampling
        // the fallback as ORM/emission. No descriptors are updated in Record.
        const std::array< Rhi::DescriptorImageWrite, 5 > writes = {
            { { bake.mySet, 0, Rhi_DescriptorType::CombinedImageSampler, aState.myLinearSampler, aMaterial.myBaseColor, Rhi_ImageLayout::ShaderReadOnly },
              { bake.mySet, 1, Rhi_DescriptorType::CombinedImageSampler, aState.myLinearSampler, aMaterial.myOrm ? aMaterial.myOrm : aMaterial.myBaseColor,
                Rhi_ImageLayout::ShaderReadOnly },
              { bake.mySet, 2, Rhi_DescriptorType::CombinedImageSampler, aState.myLinearSampler, aMaterial.myEmission ? aMaterial.myEmission : aMaterial.myBaseColor,
                Rhi_ImageLayout::ShaderReadOnly },
              { bake.mySet, 3, Rhi_DescriptorType::StorageImage, {}, aState.myDiffuseAtlas, Rhi_ImageLayout::General },
              { bake.mySet, 4, Rhi_DescriptorType::StorageImage, {}, aState.myEmissionAtlas, Rhi_ImageLayout::General } }
        };
        Rhi::DeviceUpdateDescriptorImages( aDevice, writes.data(), uint32_t( writes.size() ) );
        aState.myMaterialBakes.push_back( bake );
        return true;
    }

    bool UploadMaterials( Rhi_Device& aDevice, const std::vector< MaterialInput >& aMaterials, PassState& aState ) {
        std::vector< Gpu_DdgiMaterial > surfaces;
        surfaces.reserve( aMaterials.size() );
        for ( const auto& material : aMaterials ) {
            const bool doubleSided = ( uint32_t( material.myParams.myChannels.myEmissiveFactor.w ) & 2u ) != 0;
            surfaces.push_back( { glm::vec4( material.myParams.myChannels.mySurface.x, float( material.myParams.myAlphaMode ), float( doubleSided ), 0 ) } );
        }
        aState.myMaterials = UploadStorageBuffer( aDevice, surfaces.data(), surfaces.size() * sizeof( Gpu_DdgiMaterial ), sizeof( Gpu_DdgiMaterial ) );

        const uint32_t materialCount = uint32_t( aMaterials.size() );
        const uint32_t atlasWidth    = kDdgiMaterialColumns * kDdgiMaterialTile;
        const uint32_t atlasHeight   = ( ( materialCount + kDdgiMaterialColumns - 1 ) / kDdgiMaterialColumns ) * kDdgiMaterialTile;
        aState.myDiffuseAtlas        = CreateAtlasTexture( aDevice, atlasWidth, atlasHeight, Rhi_Format::RGBA16_Sfloat, false );
        aState.myEmissionAtlas       = CreateAtlasTexture( aDevice, atlasWidth, atlasHeight, Rhi_Format::RGBA16_Sfloat, false );
        aState.myBakePool            = CreateDescriptorPool(
            aDevice, materialCount, { { Rhi_DescriptorType::CombinedImageSampler, materialCount * 3 }, { Rhi_DescriptorType::StorageImage, materialCount * 2 } } );
        if ( !aState.myMaterials || !aState.myDiffuseAtlas || !aState.myEmissionAtlas || !aState.myBakePool ) {
            return false;
        }

        for ( uint32_t material = 0; material < materialCount; ++material ) {
            if ( !CreateMaterialBake( aDevice, aMaterials[ material ], material, aState ) ) {
                return false;
            }
        }
        return true;
    }

}  // namespace

bool CreatePipeline( Rhi_Device& aDevice, const PipelineInitDesc& desc, PassState& aState ) {
    if ( aState.myPipelineReady ) {
        return true;
    }
    if ( !Rhi::DeviceHasLogicalDevice( aDevice ) || !desc.myBakeSpirvCode || !desc.mySpirvCode || desc.myFramesInFlight > kMaxFramesInFlight ) {
        return false;
    }
    // Binding order mirrors DdgiProbeUpdate.comp. Explicit entries make changes
    // to the world geometry, immutable histories, or sky input easy to audit.
    const std::array< Rhi_DescriptorType, 14 > probeTypes = {
        Rhi_DescriptorType::StorageImage,          // 0: irradiance output
        Rhi_DescriptorType::StorageImage,          // 1: distance output
        Rhi_DescriptorType::CombinedImageSampler,  // 2: diffuse materials
        Rhi_DescriptorType::CombinedImageSampler,  // 3: emissive materials
        Rhi_DescriptorType::StorageBuffer,         // 4: BVH nodes
        Rhi_DescriptorType::StorageBuffer,         // 5: triangle material IDs
        Rhi_DescriptorType::StorageBuffer,         // 6: material surface flags
        Rhi_DescriptorType::StorageBuffer,         // 7..10: triangle pages
        Rhi_DescriptorType::StorageBuffer,        Rhi_DescriptorType::StorageBuffer, Rhi_DescriptorType::StorageBuffer,
        Rhi_DescriptorType::CombinedImageSampler,  // 11: irradiance history
        Rhi_DescriptorType::CombinedImageSampler,  // 12: distance history
        Rhi_DescriptorType::CombinedImageSampler   // 13: sky radiance
    };
    std::vector< Rhi::DescriptorSetLayoutBinding > bindings;
    for ( uint32_t binding = 0; binding < probeTypes.size(); ++binding ) {
        bindings.push_back( { binding, probeTypes[ binding ], 1, Rhi_ShaderStage::Compute } );
    }

    if ( !CreateComputePipeline( aDevice, bindings, sizeof( ProbePush ), desc.mySpirvCode, desc.mySpirvBytes, aState.mySetLayout, aState.myLayout, aState.myPipeline ) ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }
    bindings.clear();
    for ( uint32_t i = 0; i < 5; i++ )
        bindings.push_back( { i, i < 3 ? Rhi_DescriptorType::CombinedImageSampler : Rhi_DescriptorType::StorageImage, 1, Rhi_ShaderStage::Compute } );
    if ( !CreateComputePipeline( aDevice, bindings, sizeof( MaterialPush ), desc.myBakeSpirvCode, desc.myBakeSpirvBytes, aState.myBakeSetLayout, aState.myBakeLayout,
                                 aState.myBakePipeline ) ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }
    Rhi::SamplerDesc sampler{};
    sampler.myMagFilter    = Rhi_Filter::Linear;
    sampler.myMinFilter    = Rhi_Filter::Linear;
    aState.myLinearSampler = Rhi::DeviceCreateSampler( aDevice, sampler );
    uint32_t frames        = desc.myFramesInFlight ? desc.myFramesInFlight : kMaxFramesInFlight;
    aState.myPool          = CreateDescriptorPool(
        aDevice, frames,
        { { Rhi_DescriptorType::StorageImage, frames * 2 }, { Rhi_DescriptorType::CombinedImageSampler, frames * 5 }, { Rhi_DescriptorType::StorageBuffer, frames * 7 } } );
    if ( !aState.myPool || !aState.myLinearSampler ) {
        DestroyPipeline( aDevice, aState );
        return false;
    }
    for ( uint32_t i = 0; i < frames; i++ ) {
        aState.mySets[ i ] = Rhi::DeviceAllocateDescriptorSet( aDevice, aState.myPool, aState.mySetLayout );
        if ( !aState.mySets[ i ] ) {
            DestroyPipeline( aDevice, aState );
            return false;
        }
    }
    aState.mySetsAllocated = true;
    aState.myPipelineReady = true;
    return true;
}

void DestroyPipeline( Rhi_Device& aDevice, PassState& aState ) {
    DestroySceneResources( aDevice, aState );
    Rhi::DeviceDestroyPipeline( aDevice, aState.myPipeline );
    Rhi::DeviceDestroyPipelineLayout( aDevice, aState.myLayout );
    Rhi::DeviceDestroyDescriptorPool( aDevice, aState.myPool );
    Rhi::DeviceDestroyDescriptorSetLayout( aDevice, aState.mySetLayout );
    Rhi::DeviceDestroyPipeline( aDevice, aState.myBakePipeline );
    Rhi::DeviceDestroyPipelineLayout( aDevice, aState.myBakeLayout );
    Rhi::DeviceDestroyDescriptorSetLayout( aDevice, aState.myBakeSetLayout );
    Rhi::DeviceDestroySampler( aDevice, aState.myLinearSampler );
    aState.mySets          = {};
    aState.mySetsAllocated = false;
    aState.myPipelineReady = false;
}

void DestroyImages( Rhi_Device& aDevice, PassState& aState ) {
    Rhi::DeviceDestroyTexture( aDevice, aState.myIrradianceAtlas );
    Rhi::DeviceDestroyTexture( aDevice, aState.myVisibilityAtlas );
    Rhi::DeviceDestroyTexture( aDevice, aState.myIrradianceHistory );
    Rhi::DeviceDestroyTexture( aDevice, aState.myVisibilityHistory );
    aState.myAtlasWidth  = 0;
    aState.myAtlasHeight = 0;
    aState.myImagesReady = false;
}

void Destroy( Rhi_Device& aDevice, PassState& aState ) {
    DestroyImages( aDevice, aState );
    DestroyPipeline( aDevice, aState );
}

bool CreateOrRecreateImages( Rhi_Device& aDevice, const ImageInitDesc& desc, PassState& aState ) {
    const uint64_t columns = uint64_t( desc.myProbeCountX ) * desc.myProbeCountY;
    if ( !aState.myPipelineReady || !columns || !desc.myProbeCountZ || columns * 16 > 8192 || uint64_t( desc.myProbeCountZ ) * 16 > 8192 ) {
        return false;
    }
    uint32_t w = uint32_t( columns ), h = desc.myProbeCountZ;
    if ( aState.myImagesReady && aState.myAtlasWidth == w && aState.myAtlasHeight == h ) {
        return true;
    }
    DestroyImages( aDevice, aState );
    aState.myIrradianceAtlas   = CreateAtlasTexture( aDevice, w * 8, h * 8, Rhi_Format::RGBA16_Sfloat, true );
    aState.myIrradianceHistory = CreateAtlasTexture( aDevice, w * 8, h * 8, Rhi_Format::RGBA16_Sfloat, true );
    aState.myVisibilityAtlas   = CreateAtlasTexture( aDevice, w * 16, h * 16, Rhi_Format::RG16_Sfloat, true );
    aState.myVisibilityHistory = CreateAtlasTexture( aDevice, w * 16, h * 16, Rhi_Format::RG16_Sfloat, true );
    if ( !aState.myIrradianceAtlas || !aState.myIrradianceHistory || !aState.myVisibilityAtlas || !aState.myVisibilityHistory ) {
        DestroyImages( aDevice, aState );
        return false;
    }
    aState.myAtlasWidth  = w;
    aState.myAtlasHeight = h;
    aState.myImagesReady = true;
    return true;
}

bool UpdateScene( Rhi_Device& aDevice, const Gfx_DdgiScene& aScene, const std::vector< MaterialInput >& aMaterials, PassState& aState ) {
    DestroySceneResources( aDevice, aState );
    if ( !aState.myPipelineReady || aMaterials.empty() || aMaterials.size() > 512 ) {
        return false;
    }

    if ( !UploadWorldGeometry( aDevice, aScene, aState ) || !UploadMaterials( aDevice, aMaterials, aState ) ) {
        DestroySceneResources( aDevice, aState );
        return false;
    }

    // Cross-pass sky views are supplied by RenderCore before command recording.
    aState.mySceneReady = true;
    return true;
}

void UpdateDescriptors( Rhi_Device& aDevice, const DescriptorUpdateDesc& aDesc, PassState& aState ) {
    if ( !aState.mySceneReady || !aState.myImagesReady || !aState.mySetsAllocated || !aDesc.mySky ) {
        return;
    }
    const uint32_t frames = aDesc.myFramesInFlight ? aDesc.myFramesInFlight : kMaxFramesInFlight;
    for ( uint32_t frame = 0; frame < std::min( frames, kMaxFramesInFlight ); ++frame ) {
        auto                                     set = aState.mySets[ frame ];
        std::vector< Rhi::DescriptorImageWrite > images;
        images.push_back( { set, 0, Rhi_DescriptorType::StorageImage, {}, aState.myIrradianceAtlas, Rhi_ImageLayout::General } );
        images.push_back( { set, 1, Rhi_DescriptorType::StorageImage, {}, aState.myVisibilityAtlas, Rhi_ImageLayout::General } );
        for ( auto pair : std::array< std::pair< uint32_t, Rhi_Texture >, 4 >{
                  { { 2, aState.myDiffuseAtlas }, { 3, aState.myEmissionAtlas }, { 11, aState.myIrradianceHistory }, { 12, aState.myVisibilityHistory } } } )
            images.push_back( { set, pair.first, Rhi_DescriptorType::CombinedImageSampler, aState.myLinearSampler, pair.second, Rhi_ImageLayout::ShaderReadOnly } );
        images.push_back( { set, 13, Rhi_DescriptorType::CombinedImageSampler, aState.myLinearSampler, aDesc.mySky, Rhi_ImageLayout::ShaderReadOnly } );

        Rhi::DeviceUpdateDescriptorImages( aDevice, images.data(), uint32_t( images.size() ) );

        std::vector< Rhi::DescriptorBufferWrite > buffers = { { set, 4, Rhi_DescriptorType::StorageBuffer, aState.myNodes, 0, 0 },
                                                              { set, 5, Rhi_DescriptorType::StorageBuffer, aState.myMaterialIds, 0, 0 },
                                                              { set, 6, Rhi_DescriptorType::StorageBuffer, aState.myMaterials, 0, 0 } };
        for ( uint32_t i = 0; i < 4; i++ )
            buffers.push_back( { set, 7 + i, Rhi_DescriptorType::StorageBuffer, aState.myTriangles[ i ], 0, 0 } );
        Rhi::DeviceUpdateDescriptorBuffers( aDevice, buffers.data(), uint32_t( buffers.size() ) );
    }
}

void RecordMaterialBake( Rhi_CommandList& aCommandList, PassState& aState ) {
    if ( aState.myMaterialsBaked || !aState.mySceneReady ) {
        return;
    }
    for ( auto t : { aState.myDiffuseAtlas, aState.myEmissionAtlas } )
        TransitionTexture( aCommandList, t, Rhi_ImageLayout::Undefined, Rhi_ImageLayout::General, Rhi_Access::None, Rhi_Access::ShaderWrite, Rhi_PipelineStage::TopOfPipe,
                           Rhi_PipelineStage::ComputeShader );
    Rhi::CommandListBindPipeline( aCommandList, Rhi_PipelineBindPoint::Compute, aState.myBakePipeline );
    // Each material owns a descriptor set; no descriptor mutation while recording.
    for ( const auto& bake : aState.myMaterialBakes ) {
        Rhi::CommandListBindDescriptorSet( aCommandList, Rhi_PipelineBindPoint::Compute, aState.myBakeLayout, 0, bake.mySet );
        Rhi::CommandListPushConstants( aCommandList, aState.myBakeLayout, Rhi_ShaderStage::Compute, 0, sizeof( MaterialPush ), &bake.myPush );
        Rhi::CommandListDispatch( aCommandList, 9, 9, 1 );

        // Dispatches write disjoint material tiles, but synchronization validation
        // tracks the whole image. Publish writes before the next material bake.
        for ( auto t : { aState.myDiffuseAtlas, aState.myEmissionAtlas } )
            TransitionTexture( aCommandList, t, Rhi_ImageLayout::General, Rhi_ImageLayout::General, Rhi_Access::ShaderWrite, Rhi_Access::ShaderWrite,
                               Rhi_PipelineStage::ComputeShader, Rhi_PipelineStage::ComputeShader );
    }
    for ( auto t : { aState.myDiffuseAtlas, aState.myEmissionAtlas } )
        TransitionTexture( aCommandList, t, Rhi_ImageLayout::General, Rhi_ImageLayout::ShaderReadOnly, Rhi_Access::ShaderWrite, Rhi_Access::ShaderRead,
                           Rhi_PipelineStage::ComputeShader, Rhi_PipelineStage::ComputeShader );
    aState.myMaterialsBaked = true;
}

void RecordProbeUpdate( Rhi_CommandList& aCommandList, const GpuResources& gpu, const RecordInput& input ) {
    if ( !Rhi::CommandListIsRecordingReady( aCommandList ) || !input.myAtlasWidth || !input.myAtlasHeight ) {
        return;
    }
    CopyProbeHistory( aCommandList, gpu.myIrradianceAtlas, gpu.myIrradianceHistory, input.myAtlasWidth * 8, input.myAtlasHeight * 8 );
    CopyProbeHistory( aCommandList, gpu.myVisibilityAtlas, gpu.myVisibilityHistory, input.myAtlasWidth * 16, input.myAtlasHeight * 16 );
    Rhi::CommandListBindPipeline( aCommandList, Rhi_PipelineBindPoint::Compute, gpu.myPipeline );
    Rhi::CommandListBindDescriptorSet( aCommandList, Rhi_PipelineBindPoint::Compute, gpu.myLayout, 0, gpu.mySet );
    Rhi::CommandListPushConstants( aCommandList, gpu.myLayout, Rhi_ShaderStage::Compute, 0, sizeof( ProbePush ), &input.myPush );
    if ( input.myDebugLabels )
        Rhi::CommandListBeginDebugLabel( aCommandList, "Pass=DDGI WorldRayUpdate" );
    // A reset dispatches all tiles for cheap clearing; only the budgeted prefix
    // traces rays. Other frames dispatch exactly the update budget.
    const uint32_t workgroupCount = ( input.myPush.updateInfo.w & 2u ) ? input.myPush.probeGrid.w : input.myPush.updateInfo.y;
    Rhi::CommandListDispatch( aCommandList, workgroupCount, 1, 1 );
    if ( input.myDebugLabels )
        Rhi::CommandListEndDebugLabel( aCommandList );
    for ( auto t : { gpu.myIrradianceAtlas, gpu.myVisibilityAtlas } )
        TransitionTexture( aCommandList, t, Rhi_ImageLayout::General, Rhi_ImageLayout::ShaderReadOnly, Rhi_Access::ShaderWrite, Rhi_Access::ShaderRead,
                           Rhi_PipelineStage::ComputeShader, Rhi_PipelineStage::FragmentShader | Rhi_PipelineStage::ComputeShader );
}
}  // namespace Gfx_DdgiPass
