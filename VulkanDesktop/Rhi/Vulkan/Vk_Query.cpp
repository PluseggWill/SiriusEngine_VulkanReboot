#include "../Rhi_Query.h"

#include "../../Util/Util_Logger.h"
#include "Vk_FormatMap.h"
#include "Vk_NativeBridge.h"

namespace {

using RhiVkInternal::QueryPoolImpl;

static_assert( sizeof( QueryPoolImpl ) <= Rhi_QueryPool::kStorageSize, "QueryPoolImpl exceeds Rhi_QueryPool inline storage." );
static_assert( alignof( QueryPoolImpl ) <= Rhi_QueryPool::kStorageAlign, "QueryPoolImpl exceeds Rhi_QueryPool inline alignment." );

}  // namespace

double Rhi_ComputeTimestampDeltaMs( uint64_t aBegin, uint64_t anEnd, float aTimestampPeriodNs, uint32_t aValidBits ) noexcept {
    if ( aTimestampPeriodNs <= 0.0f ) {
        return 0.0;
    }
    uint64_t elapsedTicks = 0;
    if ( aValidBits == 0 || aValidBits >= 64 ) {
        elapsedTicks = anEnd - aBegin;
    }
    else {
        const uint64_t mask  = ( uint64_t{ 1 } << aValidBits ) - 1u;
        const uint64_t begin = aBegin & mask;
        const uint64_t end   = anEnd & mask;
        elapsedTicks         = end >= begin ? ( end - begin ) : ( ( mask - begin ) + 1u + end );
    }
    return static_cast< double >( elapsedTicks ) * static_cast< double >( aTimestampPeriodNs ) / 1'000'000.0;
}

Rhi_QueryPool::~Rhi_QueryPool() {
    Shutdown();
}

Rhi_QueryPool::Rhi_QueryPool( Rhi_QueryPool&& aOther ) noexcept {
    myStorage.MoveFrom< QueryPoolImpl >( aOther.myStorage );
}

Rhi_QueryPool& Rhi_QueryPool::operator=( Rhi_QueryPool&& aOther ) noexcept {
    if ( this != &aOther ) {
        Shutdown();
        myStorage.MoveFrom< QueryPoolImpl >( aOther.myStorage );
    }
    return *this;
}

void Rhi_QueryPool::Shutdown() {
    if ( !myStorage.IsValid() ) {
        return;
    }
    QueryPoolImpl& impl = myStorage.Get< QueryPoolImpl >();
    vkDestroyQueryPool( impl.myDevice, impl.myPool, nullptr );
    myStorage.Destroy< QueryPoolImpl >();
}

Rhi_QueryType Rhi_QueryPool::GetType() const {
    return myStorage.IsValid() ? myStorage.Get< QueryPoolImpl >().myType : Rhi_QueryType::Timestamp;
}

uint32_t Rhi_QueryPool::GetQueryCount() const {
    return myStorage.IsValid() ? myStorage.Get< QueryPoolImpl >().myQueryCount : 0;
}

bool Rhi_QueryPool::ReadTimestampResults( uint32_t aFirstQuery, uint32_t aQueryCount, Rhi_QueryTimestampResult* aOutResults ) const {
    if ( !myStorage.IsValid() || aOutResults == nullptr || aQueryCount == 0 ) {
        return false;
    }
    const QueryPoolImpl& impl = myStorage.Get< QueryPoolImpl >();
    if ( impl.myType != Rhi_QueryType::Timestamp || aFirstQuery > impl.myQueryCount || aQueryCount > impl.myQueryCount - aFirstQuery ) {
        return false;
    }

    const VkResult res =
        vkGetQueryPoolResults( impl.myDevice, impl.myPool, aFirstQuery, aQueryCount, static_cast< size_t >( aQueryCount ) * sizeof( Rhi_QueryTimestampResult ), aOutResults,
                               sizeof( Rhi_QueryTimestampResult ), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT );
    return res == VK_SUCCESS || res == VK_NOT_READY;
}

void Rhi_QueryPool::SetDebugName( const char* aName ) {
    if ( !myStorage.IsValid() ) {
        return;
    }
    const QueryPoolImpl& impl = myStorage.Get< QueryPoolImpl >();
    RhiVkInternal::SetObjectDebugName( impl.myDevice, impl.mySetDebugName, VK_OBJECT_TYPE_QUERY_POOL, reinterpret_cast< uint64_t >( impl.myPool ), aName );
}

namespace RhiVkInternal {

Rhi_QueryPool CreateQueryPoolFromVk( VkDevice aDevice, const Rhi_QueryPoolDesc& aDesc, PFN_vkSetDebugUtilsObjectNameEXT aSetDebugName ) {
    Rhi_QueryPool pool;
    if ( aDevice == VK_NULL_HANDLE || aDesc.myQueryCount == 0 ) {
        return pool;
    }

    VkQueryPoolCreateInfo createInfo{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    createInfo.queryType  = RhiVkFormatMap::ToVkQueryType( aDesc.myType );
    createInfo.queryCount = aDesc.myQueryCount;
    if ( aDesc.myType == Rhi_QueryType::PipelineStatistics ) {
        createInfo.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_VERTICES_BIT | VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT
                                        | VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT | VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT
                                        | VK_QUERY_PIPELINE_STATISTIC_COMPUTE_SHADER_INVOCATIONS_BIT;
    }

    VkQueryPool vkPool = VK_NULL_HANDLE;
    if ( vkCreateQueryPool( aDevice, &createInfo, nullptr, &vkPool ) != VK_SUCCESS ) {
        UtilLogger::Error( "RHI", "vkCreateQueryPool failed." );
        return pool;
    }

    pool.Storage().Emplace< QueryPoolImpl >( QueryPoolImpl{ aDevice, vkPool, aSetDebugName, aDesc.myQueryCount, aDesc.myType } );
    pool.SetDebugName( aDesc.myDebugName );
    return pool;
}

}  // namespace RhiVkInternal

namespace RhiVkBridge {

void CmdResetQueryPool( VkCommandBuffer aCommandBuffer, const Rhi_QueryPool& aPool, uint32_t aFirstQuery, uint32_t aQueryCount ) noexcept {
    if ( aCommandBuffer == VK_NULL_HANDLE || !aPool.IsValid() || aQueryCount == 0 ) {
        return;
    }
    const QueryPoolImpl& impl = aPool.Storage().Get< QueryPoolImpl >();
    if ( aFirstQuery <= impl.myQueryCount && aQueryCount <= impl.myQueryCount - aFirstQuery ) {
        vkCmdResetQueryPool( aCommandBuffer, impl.myPool, aFirstQuery, aQueryCount );
    }
}

void CmdWriteTimestamp( VkCommandBuffer aCommandBuffer, Rhi_PipelineStage aStage, const Rhi_QueryPool& aPool, uint32_t aQueryIndex ) noexcept {
    if ( aCommandBuffer == VK_NULL_HANDLE || !aPool.IsValid() ) {
        return;
    }
    const QueryPoolImpl& impl = aPool.Storage().Get< QueryPoolImpl >();
    if ( aQueryIndex < impl.myQueryCount ) {
        vkCmdWriteTimestamp2( aCommandBuffer, RhiVkFormatMap::ToVkStageFlags2( aStage ), impl.myPool, aQueryIndex );
    }
}

}  // namespace RhiVkBridge
