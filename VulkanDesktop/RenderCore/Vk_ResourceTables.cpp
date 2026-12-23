#include "Vk_ResourceTables.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <utility>

#include "../Util/Util_EngineConfig.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "../Util/Util_WorkerPool.h"
#include "Vk_DataStruct.h"
#include "Vk_DescriptorPolicy.h"
#include "Vk_ResourceContext.h"
#include "Vk_TextureLoader.h"

namespace {

size_t StreamingWorkerCount() {
    const unsigned int hardwareThreads = std::thread::hardware_concurrency();
    return std::max< size_t >( 1, std::min< size_t >( 4, hardwareThreads > 1 ? hardwareThreads - 1 : 1 ) );
}

size_t MeshCpuByteSize( const Gfx_MeshCpu& aMesh ) {
    return aMesh.myVertices.size() * sizeof( Gfx_Vertex ) + aMesh.myIndices.size() * sizeof( uint32_t );
}

Gfx_MeshCpu MakeFallbackMesh() {
    Gfx_MeshCpu mesh{};
    mesh.myVertices = {
        { { -0.5f, 0.0f, 0.0f }, { 1.0f, 0.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
        { { 0.5f, 0.0f, 0.0f }, { 1.0f, 0.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
        { { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 1.0f }, { 0.5f, 1.0f }, { 0.0f, 0.0f, 1.0f } },
    };
    mesh.myIndices           = { 0, 1, 2 };
    mesh.myLocalBounds.myMin = { -0.5f, 0.0f, 0.0f };
    mesh.myLocalBounds.myMax = { 0.5f, 1.0f, 0.0f };
    return mesh;
}

struct DecodedTextureEntry {
    Vk_TextureCpuData myData{};
    bool              myFailed = false;
};

struct DecodedMeshEntry {
    Gfx_MeshCpu myData{};
    bool        myFailed = false;
};

struct DeviceLocalMemoryBudget {
    uint64_t myUsage  = 0;
    uint64_t myBudget = 0;
};

DeviceLocalMemoryBudget QueryDeviceLocalMemoryBudget( VkPhysicalDevice aPhysicalDevice, VmaAllocator anAllocator ) {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties( aPhysicalDevice, &properties );

    VmaBudget budgets[ VK_MAX_MEMORY_HEAPS ]{};
    vmaGetHeapBudgets( anAllocator, budgets );

    DeviceLocalMemoryBudget result{};
    for ( uint32_t heap = 0; heap < properties.memoryHeapCount; ++heap ) {
        if ( ( properties.memoryHeaps[ heap ].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) == 0 ) {
            continue;
        }
        result.myUsage += static_cast< uint64_t >( budgets[ heap ].usage );
        result.myBudget += static_cast< uint64_t >( budgets[ heap ].budget );
    }
    return result;
}

void DestroyTextureList( std::vector< Vk_TextureResource >& aTextures, VkDevice aDevice, VmaAllocator aAllocator ) {
    for ( Vk_TextureResource& texture : aTextures ) {
        if ( texture.ImageView() != VK_NULL_HANDLE ) {
            vkDestroyImageView( aDevice, texture.ImageView(), nullptr );
            texture.ImageView() = VK_NULL_HANDLE;
        }
        if ( texture.Image() != VK_NULL_HANDLE ) {
            vmaDestroyImage( aAllocator, texture.Image(), texture.Allocation() );
            texture.Image()      = VK_NULL_HANDLE;
            texture.Allocation() = VK_NULL_HANDLE;
        }
    }
}

std::vector< DecodedTextureEntry > DecodeTexturesOnWorkers( const Util_EngineConfig& aConfig, const std::vector< Gfx_TextureManifestEntry >& someEntries,
                                                            Util_WorkerPool& aWorkers, uint64_t& someDecodedBytes, uint32_t& someFailures ) {
    std::vector< std::future< Vk_TextureCpuData > > futures;
    futures.reserve( someEntries.size() );
    for ( const Gfx_TextureManifestEntry& entry : someEntries ) {
        const std::string path = entry.myPath;
        const int         srgb = entry.mySrgb;
        futures.push_back( aWorkers.Enqueue( [ &aConfig, path, srgb ]() { return Vk_TextureLoader::DecodeTexture( aConfig, path, srgb ); } ) );
    }

    std::vector< DecodedTextureEntry > decoded( someEntries.size() );
    for ( size_t i = 0; i < someEntries.size(); ++i ) {
        try {
            decoded[ i ].myData = futures[ i ].get();
        }
        catch ( const std::exception& error ) {
            decoded[ i ].myFailed = true;
            decoded[ i ].myData   = Vk_TextureLoader::MakeFallbackTexture();
            ++someFailures;
            UtilLogger::Error( "STREAM", "Texture decode failed; using magenta fallback: path=" + someEntries[ i ].myPath + " error=" + error.what() );
        }
        someDecodedBytes += static_cast< uint64_t >( decoded[ i ].myData.ByteSize() );
    }
    return decoded;
}

std::vector< DecodedMeshEntry > DecodeMeshesOnWorkers( const Util_EngineConfig& aConfig, const std::vector< Gfx_MeshManifestEntry >& someEntries, Util_WorkerPool& aWorkers,
                                                       uint64_t& someDecodedBytes, uint32_t& someFailures ) {
    std::vector< std::future< Gfx_MeshCpu > > futures;
    futures.reserve( someEntries.size() );
    for ( const Gfx_MeshManifestEntry& entry : someEntries ) {
        const std::string resolvedPath = UtilLoader::ResolvePath( aConfig, entry.myPath );
        futures.push_back( aWorkers.Enqueue( [ resolvedPath ]() {
            Gfx_MeshCpu mesh{};
            mesh.LoadFromPath( resolvedPath );
            return mesh;
        } ) );
    }

    std::vector< DecodedMeshEntry > decoded( someEntries.size() );
    for ( size_t i = 0; i < someEntries.size(); ++i ) {
        try {
            decoded[ i ].myData = futures[ i ].get();
        }
        catch ( const std::exception& error ) {
            decoded[ i ].myFailed = true;
            decoded[ i ].myData   = MakeFallbackMesh();
            ++someFailures;
            UtilLogger::Error( "STREAM", "Mesh decode failed; using triangle fallback: path=" + someEntries[ i ].myPath + " error=" + error.what() );
        }
        someDecodedBytes += static_cast< uint64_t >( MeshCpuByteSize( decoded[ i ].myData ) );
    }
    return decoded;
}

}  // namespace

void Vk_ResourceTables::Clear() {
    myMeshes.clear();
    myMaterials.clear();
    myTextures.clear();
    myMaterialTextureIds.clear();
    myMaterialTableGeneration = 0;
}

void Vk_ResourceTables::DestroyTextureGpuResources( VkDevice aDevice, VmaAllocator aAllocator ) {
    DestroyTextureList( myTextures, aDevice, aAllocator );
}

Vk_DeletionQueue Vk_ResourceTables::ReloadTexturesAndMaterials( const Util_EngineConfig& aConfig, const Gfx_ResourceManifest& aManifest, const Vk_ResourceContext& aContext,
                                                                uint32_t& aTextureMipLevels, VkPipeline aOpaquePipeline, VkPipeline aTransparentPipeline,
                                                                VkPipelineLayout aLayout, VkDevice aDevice, VmaAllocator aAllocator ) {
    if ( aManifest.myMaterials.size() > VkDescriptorPolicy::kMaxSceneMaterials ) {
        throw std::runtime_error( "ReloadTexturesAndMaterials: material count exceeds kMaxSceneMaterials" );
    }
    if ( aManifest.myTextures.size() > VkDescriptorPolicy::kMaxSceneTextures ) {
        throw std::runtime_error( "ReloadTexturesAndMaterials: texture count exceeds kMaxSceneTextures" );
    }
    if ( aManifest.myTextures.size() > VkDescriptorPolicy::kMaxBindlessTextures ) {
        throw std::runtime_error( "ReloadTexturesAndMaterials: texture count exceeds kMaxBindlessTextures" );
    }

    // Stage into temps first so a failed texture load leaves the live GPU tables intact.
    std::vector< Vk_TextureResource >  oldTextures         = std::move( myTextures );
    std::vector< Vk_MaterialResource > oldMaterials        = std::move( myMaterials );
    std::vector< uint32_t >            oldMaterialTexIds   = std::move( myMaterialTextureIds );
    const uint32_t                     oldTextureMipLevels = aTextureMipLevels;

    myTextures.clear();
    myMaterials.clear();
    myMaterialTextureIds.clear();
    myTextures.reserve( aManifest.myTextures.size() );
    myMaterials.reserve( aManifest.myMaterials.size() );
    myMaterialTextureIds.reserve( aManifest.myMaterials.size() );

    aTextureMipLevels      = 1;
    bool uploadBatchActive = false;
    try {
        Util_WorkerPool                    workers( StreamingWorkerCount() );
        uint64_t                           decodedBytes = 0;
        uint32_t                           failures     = 0;
        const auto                         decodeStart  = std::chrono::steady_clock::now();
        std::vector< DecodedTextureEntry > decoded      = DecodeTexturesOnWorkers( aConfig, aManifest.myTextures, workers, decodedBytes, failures );
        const double                       decodeMs     = std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - decodeStart ).count();

        aContext.BeginSceneUploadBatch();
        uploadBatchActive = true;
        for ( size_t i = 0; i < aManifest.myTextures.size(); ++i ) {
            const Gfx_TextureManifestEntry& entry = aManifest.myTextures[ i ];
            if ( entry.myId >= myTextures.size() ) {
                myTextures.resize( entry.myId + 1 );
            }
            Vk_TextureResource& texture = myTextures[ entry.myId ];
            texture.myResidency         = Vk_ResourceResidency::Loading;
            Vk_TextureLoader::UploadTexture( decoded[ i ].myData, aContext, texture );
            texture.myResidency = decoded[ i ].myFailed ? Vk_ResourceResidency::Failed : Vk_ResourceResidency::Resident;
            aTextureMipLevels   = std::max( aTextureMipLevels, decoded[ i ].myData.myMipLevels );
        }
        aContext.EndSceneUploadBatch();
        uploadBatchActive = false;

        UtilLogger::Info( "STREAM", "Texture reload CPU stage workers=" + std::to_string( workers.WorkerCount() ) + " decodedBytes=" + std::to_string( decodedBytes )
                                        + " decodeMs=" + std::to_string( decodeMs ) + " failures=" + std::to_string( failures ) );

        for ( const Gfx_MaterialManifestEntry& entry : aManifest.myMaterials ) {
            VkPipeline pipeline = entry.myIsTransparent ? aTransparentPipeline : aOpaquePipeline;
            CreateMaterialEntry( entry.myId, entry.myTextureId, pipeline, aLayout, entry );
        }
    }
    catch ( ... ) {
        if ( uploadBatchActive ) {
            aContext.EndSceneUploadBatch();
        }
        DestroyTextureList( myTextures, aDevice, aAllocator );
        myTextures           = std::move( oldTextures );
        myMaterials          = std::move( oldMaterials );
        myMaterialTextureIds = std::move( oldMaterialTexIds );
        aTextureMipLevels    = oldTextureMipLevels;
        throw;
    }

    Vk_DeletionQueue retiredResources;
    retiredResources.pushFunction( [ oldTextures = std::move( oldTextures ), aDevice, aAllocator ]() mutable { DestroyTextureList( oldTextures, aDevice, aAllocator ); } );
    ++myMaterialTableGeneration;

    UtilLogger::Info( "RESOURCE-TABLE", "hot-reload textures=" + std::to_string( myTextures.size() ) + " materials=" + std::to_string( myMaterials.size() )
                                            + " materialTableGeneration=" + std::to_string( myMaterialTableGeneration )
                                            + " (meshes unchanged=" + std::to_string( myMeshes.size() ) + ")" );
    return retiredResources;
}

void Vk_ResourceTables::LoadFromManifest( const Util_EngineConfig& aConfig, const Gfx_ResourceManifest& aManifest, const Vk_ResourceContext& aContext,
                                          Vk_DeletionQueue& aSceneDeletionQueue, uint32_t& aTextureMipLevels, VkPipeline aOpaquePipeline, VkPipeline aTransparentPipeline,
                                          VkPipelineLayout aLayout ) {
    Clear();

    myMeshes.reserve( aManifest.myMeshes.size() );
    myTextures.reserve( aManifest.myTextures.size() );
    myMaterials.reserve( aManifest.myMaterials.size() );
    myMaterialTextureIds.reserve( aManifest.myMaterials.size() );

    // Stage 1 (workers): all disk I/O and CPU decode. Vulkan is intentionally
    // absent here, so the render thread never opens an asset file.
    Util_WorkerPool                    workers( StreamingWorkerCount() );
    uint64_t                           decodedBytes    = 0;
    uint32_t                           failures        = 0;
    const auto                         decodeStart     = std::chrono::steady_clock::now();
    std::vector< DecodedTextureEntry > decodedTextures = DecodeTexturesOnWorkers( aConfig, aManifest.myTextures, workers, decodedBytes, failures );
    std::vector< DecodedMeshEntry >    decodedMeshes   = DecodeMeshesOnWorkers( aConfig, aManifest.myMeshes, workers, decodedBytes, failures );
    const double                       decodeMs        = std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - decodeStart ).count();

    // Stage 2 (render thread): consume plain CPU packages and record image,
    // mip-generation and mesh-copy commands into budget-sized upload batches.
    const Vk_UploadStats uploadBefore = aContext.GetUploadStats();
    const auto           uploadStart  = std::chrono::steady_clock::now();
    aContext.BeginSceneUploadBatch();

    try {
        for ( size_t i = 0; i < aManifest.myTextures.size(); ++i ) {
            const Gfx_TextureManifestEntry& entry = aManifest.myTextures[ i ];
            if ( entry.myId >= myTextures.size() ) {
                myTextures.resize( entry.myId + 1 );
            }
            Vk_TextureResource& texture = myTextures[ entry.myId ];
            texture.myResidency         = Vk_ResourceResidency::Loading;
            Vk_TextureLoader::UploadTexture( decodedTextures[ i ].myData, aContext, texture );
            texture.myResidency = decodedTextures[ i ].myFailed ? Vk_ResourceResidency::Failed : Vk_ResourceResidency::Resident;
            aTextureMipLevels   = std::max( aTextureMipLevels, decodedTextures[ i ].myData.myMipLevels );
        }

        for ( size_t i = 0; i < aManifest.myMeshes.size(); ++i ) {
            const Gfx_MeshManifestEntry& entry = aManifest.myMeshes[ i ];
            if ( entry.myId >= myMeshes.size() ) {
                myMeshes.resize( entry.myId + 1 );
            }

            Vk_MeshResource& mesh = myMeshes[ entry.myId ];
            mesh.myResidency      = Vk_ResourceResidency::Loading;
            mesh.myCpu            = std::move( decodedMeshes[ i ].myData );
            mesh.BuildGpuBuffers( aContext );
            mesh.myResidency = decodedMeshes[ i ].myFailed ? Vk_ResourceResidency::Failed : Vk_ResourceResidency::Resident;

            const VmaAllocator       allocator    = aContext.myAllocator;
            const Vk_AllocatedBuffer vertexBuffer = mesh.myVertexBuffer;
            const Vk_AllocatedBuffer indexBuffer  = mesh.myIndexBuffer;
            aSceneDeletionQueue.pushFunction( [ allocator, vertexBuffer, indexBuffer ]() {
                if ( vertexBuffer.myBuffer != VK_NULL_HANDLE ) {
                    vmaDestroyBuffer( allocator, vertexBuffer.myBuffer, vertexBuffer.myAllocation );
                }
                if ( indexBuffer.myBuffer != VK_NULL_HANDLE ) {
                    vmaDestroyBuffer( allocator, indexBuffer.myBuffer, indexBuffer.myAllocation );
                }
            } );
        }
    }
    catch ( ... ) {
        aContext.EndSceneUploadBatch();
        throw;
    }

    aContext.EndSceneUploadBatch();
    const double                  uploadMs           = std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - uploadStart ).count();
    const Vk_UploadStats          uploadAfter        = aContext.GetUploadStats();
    const uint64_t                uploadedBytes      = uploadAfter.myBytesUploaded - uploadBefore.myBytesUploaded;
    const double                  uploadMiBPerSecond = uploadMs > 0.0 ? ( static_cast< double >( uploadedBytes ) / ( 1024.0 * 1024.0 ) ) / ( uploadMs / 1000.0 ) : 0.0;
    const DeviceLocalMemoryBudget deviceMemory       = QueryDeviceLocalMemoryBudget( aContext.myPhysicalDevice, aContext.myAllocator );

    UtilLogger::Info( "STREAM", "CPU stage workers=" + std::to_string( workers.WorkerCount() ) + " queuedBytes=" + std::to_string( decodedBytes )
                                    + " decodeMs=" + std::to_string( decodeMs ) + " failures=" + std::to_string( failures ) );
    UtilLogger::Info( "STREAM",
                      "GPU stage bytes=" + std::to_string( uploadedBytes ) + " submits=" + std::to_string( uploadAfter.mySubmitCount - uploadBefore.mySubmitCount )
                          + " waitMs=" + std::to_string( uploadAfter.myCpuWaitMilliseconds - uploadBefore.myCpuWaitMilliseconds )
                          + " bandwidthMiBps=" + std::to_string( uploadMiBPerSecond ) + " stagingPeakMiB=" + std::to_string( uploadAfter.myRingPeakUsed / ( 1024 * 1024 ) )
                          + " deviceLocalMiB=" + std::to_string( deviceMemory.myUsage / ( 1024 * 1024 ) ) + "/" + std::to_string( deviceMemory.myBudget / ( 1024 * 1024 ) ) );

    for ( const Gfx_MaterialManifestEntry& entry : aManifest.myMaterials ) {
        VkPipeline pipeline = entry.myIsTransparent ? aTransparentPipeline : aOpaquePipeline;
        CreateMaterialEntry( entry.myId, entry.myTextureId, pipeline, aLayout, entry );
    }

    ++myMaterialTableGeneration;

    UtilLogger::Info( "RESOURCE-TABLE", "meshes=" + std::to_string( myMeshes.size() ) + " materials=" + std::to_string( myMaterials.size() )
                                            + " textures=" + std::to_string( myTextures.size() ) + " materialTableGeneration=" + std::to_string( myMaterialTableGeneration ) );
}

void Vk_ResourceTables::RefreshMaterialPipelines( VkPipeline aOpaquePipeline, VkPipeline aTransparentPipeline, VkPipelineLayout aLayout ) {
    for ( Vk_MaterialResource& material : myMaterials ) {
        if ( material.myPipeline == VK_NULL_HANDLE ) {
            continue;
        }
        material.myPipeline       = material.myIsTransparent ? aTransparentPipeline : aOpaquePipeline;
        material.myPipelineLayout = aLayout;
    }
}

Vk_MaterialResource* Vk_ResourceTables::CreateMaterialEntry( uint32_t aMaterialId, uint32_t aTextureId, VkPipeline aPipeline, VkPipelineLayout aLayout,
                                                             const Gfx_MaterialManifestEntry& aSurface ) {
    if ( aMaterialId >= myMaterials.size() ) {
        myMaterials.resize( aMaterialId + 1 );
    }

    Vk_MaterialResource& material = myMaterials[ aMaterialId ];
    material.myPipeline           = aPipeline;
    material.myPipelineLayout     = aLayout;
    material.myBaseColorFactor    = aSurface.myBaseColorFactor;
    material.myRoughness          = aSurface.myRoughness;
    material.myMetallic           = aSurface.myMetallic;
    material.myAlpha              = aSurface.myAlpha;
    material.myAlphaMode          = aSurface.myAlphaMode;
    material.myIsTransparent      = aSurface.myIsTransparent;
    material.myChannels           = aSurface.myChannels;

    if ( aMaterialId >= myMaterialTextureIds.size() ) {
        myMaterialTextureIds.resize( aMaterialId + 1, UINT32_MAX );
    }
    myMaterialTextureIds[ aMaterialId ] = aTextureId;

    return &material;
}

const Vk_MeshResource& Vk_ResourceTables::GetMesh( uint32_t aMeshId ) const {
    if ( aMeshId >= myMeshes.size() || myMeshes[ aMeshId ].myCpu.myIndices.empty() ) {
        throw std::runtime_error( "Vk_ResourceTables: invalid mesh id " + std::to_string( aMeshId ) );
    }
    return myMeshes[ aMeshId ];
}

std::vector< Gfx_Bounds > Vk_ResourceTables::CollectMeshLocalBounds() const {
    std::vector< Gfx_Bounds > bounds;
    bounds.reserve( myMeshes.size() );
    for ( const Vk_MeshResource& mesh : myMeshes ) {
        bounds.push_back( mesh.myLocalBounds() );
    }
    return bounds;
}

const Vk_MaterialResource& Vk_ResourceTables::GetMaterial( uint32_t aMaterialId ) const {
    if ( aMaterialId >= myMaterials.size() || myMaterials[ aMaterialId ].myPipeline == VK_NULL_HANDLE ) {
        throw std::runtime_error( "Vk_ResourceTables: invalid material id " + std::to_string( aMaterialId ) );
    }
    return myMaterials[ aMaterialId ];
}

const Vk_TextureResource& Vk_ResourceTables::GetTexture( uint32_t aTextureId ) const {
    if ( aTextureId >= myTextures.size() || myTextures[ aTextureId ].ImageView() == VK_NULL_HANDLE ) {
        throw std::runtime_error( "Vk_ResourceTables: invalid texture id " + std::to_string( aTextureId ) );
    }
    return myTextures[ aTextureId ];
}

uint32_t Vk_ResourceTables::GetTextureIdForMaterial( uint32_t aMaterialId ) const {
    if ( aMaterialId >= myMaterialTextureIds.size() ) {
        throw std::runtime_error( "Vk_ResourceTables: invalid material id for texture lookup " + std::to_string( aMaterialId ) );
    }
    return myMaterialTextureIds[ aMaterialId ];
}
