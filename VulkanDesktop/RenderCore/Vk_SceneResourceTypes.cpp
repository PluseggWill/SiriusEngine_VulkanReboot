#include "Vk_SceneResourceTypes.h"

#include "Vk_ResourceContext.h"

void Vk_MeshResource::BuildGpuBuffers( const Vk_ResourceContext& aContext ) {
    BuildVertexBuffer( aContext );
    BuildIndexBuffer( aContext );
}

void Vk_MeshResource::BuildVertexBuffer( const Vk_ResourceContext& aContext ) {
    const VkDeviceSize bufferSize = sizeof( Gfx_Vertex ) * myCpu.myVertices.size();
    Vk_StagingSlice    staging    = aContext.StageBytes( myCpu.myVertices.data(), bufferSize );

    aContext.CreateBuffer( bufferSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VMA_MEMORY_USAGE_GPU_ONLY, myVertexBuffer, false );
    const uint64_t completion = aContext.CopyBuffer( staging.myBuffer, myVertexBuffer.myBuffer, bufferSize, staging.myReservation.myOffset );
    aContext.RetireStagingSlice( staging, completion );
}

void Vk_MeshResource::BuildIndexBuffer( const Vk_ResourceContext& aContext ) {
    myIndexCount                  = static_cast< uint32_t >( myCpu.myIndices.size() );
    const VkDeviceSize bufferSize = sizeof( uint32_t ) * static_cast< size_t >( myIndexCount );

    Vk_StagingSlice staging = aContext.StageBytes( myCpu.myIndices.data(), bufferSize );

    aContext.CreateBuffer( bufferSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VMA_MEMORY_USAGE_GPU_ONLY, myIndexBuffer, false );
    const uint64_t completion = aContext.CopyBuffer( staging.myBuffer, myIndexBuffer.myBuffer, bufferSize, staging.myReservation.myOffset );
    aContext.RetireStagingSlice( staging, completion );
}
