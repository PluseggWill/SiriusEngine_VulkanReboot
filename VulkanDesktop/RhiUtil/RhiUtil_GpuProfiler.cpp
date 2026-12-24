#include "RhiUtil_GpuProfiler.h"

#include <algorithm>

bool RhiUtil_GpuProfiler::Init( const Rhi_Device& aDevice, uint32_t aFrameCount, uint32_t aPassCount ) {
    Shutdown();
    const Rhi_DeviceCapabilities& caps = aDevice.GetCapabilities();
    if ( !aDevice.IsV2Valid() || !caps.myTimestampQueries || aFrameCount == 0 || aPassCount > ( UINT32_MAX - 2u ) / 2u ) {
        return false;
    }

    myTimestampPeriodNs  = caps.myTimestampPeriodNanoseconds;
    myTimestampValidBits = caps.myGraphicsTimestampValidBits;
    myPassCount          = aPassCount;
    myFrames.resize( aFrameCount );
    myScratchResults.resize( QueryCountPerFrame() );

    Rhi_QueryPoolDesc desc{};
    desc.myType       = Rhi_QueryType::Timestamp;
    desc.myQueryCount = QueryCountPerFrame();
    desc.myDebugName  = "RhiUtil.GpuProfiler";

    for ( FrameSlot& slot : myFrames ) {
        slot.myPool = aDevice.CreateQueryPool( desc );
        if ( !slot.myPool.IsValid() ) {
            Shutdown();
            return false;
        }
        slot.myPassWritten.assign( myPassCount, 0 );
    }

    myEnabled = true;
    return true;
}

void RhiUtil_GpuProfiler::Shutdown() {
    myFrames.clear();
    myScratchResults.clear();
    myTimestampPeriodNs  = 0.0f;
    myTimestampValidBits = 0;
    myPassCount          = 0;
    myEnabled            = false;
}

const Rhi_QueryPool* RhiUtil_GpuProfiler::GetFrameQueryPool( uint32_t aFrameIndex ) const noexcept {
    if ( !myEnabled || aFrameIndex >= myFrames.size() ) {
        return nullptr;
    }
    return &myFrames[ aFrameIndex ].myPool;
}

void RhiUtil_GpuProfiler::MarkFrameBegin( uint32_t aFrameIndex ) {
    if ( !myEnabled || aFrameIndex >= myFrames.size() ) {
        return;
    }
    FrameSlot& slot = myFrames[ aFrameIndex ];
    std::fill( slot.myPassWritten.begin(), slot.myPassWritten.end(), static_cast< uint8_t >( 0 ) );
    slot.myPendingResults = false;
}

void RhiUtil_GpuProfiler::MarkPassWritten( uint32_t aFrameIndex, uint32_t aPassIndex ) {
    if ( !myEnabled || aFrameIndex >= myFrames.size() || aPassIndex >= myPassCount ) {
        return;
    }
    myFrames[ aFrameIndex ].myPassWritten[ aPassIndex ] = 1;
}

void RhiUtil_GpuProfiler::MarkFrameEnd( uint32_t aFrameIndex ) {
    if ( !myEnabled || aFrameIndex >= myFrames.size() ) {
        return;
    }
    myFrames[ aFrameIndex ].myPendingResults = true;
}

bool RhiUtil_GpuProfiler::ResolveFrame( uint32_t aFrameIndex, float& aOutFrameMs, RhiUtil_GpuPassSample* aOutPasses, uint32_t aMaxPasses, uint32_t& aOutPassCount ) {
    aOutPassCount = 0;
    if ( !myEnabled || aFrameIndex >= myFrames.size() ) {
        return false;
    }
    FrameSlot& slot = myFrames[ aFrameIndex ];
    if ( !slot.myPendingResults ) {
        return false;
    }

    const uint32_t queryCount = QueryCountPerFrame();
    if ( !slot.myPool.ReadTimestampResults( 0, queryCount, myScratchResults.data() ) ) {
        return false;
    }
    if ( myScratchResults[ FrameBeginQuery() ].myAvailability == 0 || myScratchResults[ FrameEndQuery() ].myAvailability == 0 ) {
        return false;
    }
    slot.myPendingResults = false;

    const auto deltaMs = [ this ]( uint32_t aBeginIdx, uint32_t anEndIdx ) {
        return static_cast< float >(
            Rhi_ComputeTimestampDeltaMs( myScratchResults[ aBeginIdx ].myTimestamp, myScratchResults[ anEndIdx ].myTimestamp, myTimestampPeriodNs, myTimestampValidBits ) );
    };

    if ( aOutPasses != nullptr && aMaxPasses > 0 ) {
        for ( uint32_t i = 0; i < myPassCount && aOutPassCount < aMaxPasses; ++i ) {
            const uint32_t beginIdx = PassBeginQuery( i );
            const uint32_t endIdx   = PassEndQuery( i );
            if ( slot.myPassWritten[ i ] == 0 || myScratchResults[ beginIdx ].myAvailability == 0 || myScratchResults[ endIdx ].myAvailability == 0 ) {
                continue;
            }
            aOutPasses[ aOutPassCount++ ] = { i, deltaMs( beginIdx, endIdx ) };
        }
    }

    aOutFrameMs = deltaMs( FrameBeginQuery(), FrameEndQuery() );
    return true;
}
