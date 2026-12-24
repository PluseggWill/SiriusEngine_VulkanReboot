// RhiTests_PhaseA: backend-agnostic Phase A contract tests (intentionally ZERO <vulkan/vulkan.h>).

#include "../Rhi/Rhi_Device.h"
#include "../Rhi/Rhi_Instance.h"
#include "../Rhi/Rhi_Query.h"
#include "../Rhi/Rhi_Queue.h"
#include "../Rhi/Rhi_Storage.h"
#include "../Rhi/Rhi_SwapChain.h"
#include "../Rhi/Rhi_Types.h"
#include "../RhiUtil/RhiUtil_DeletionQueue.h"
#include "../RhiUtil/RhiUtil_GpuProfiler.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace {

void Expect( int& aFailures, bool aCondition, const char* aMessage ) {
    if ( !aCondition ) {
        std::cerr << "[FAIL] " << aMessage << '\n';
        std::cerr.flush();
        ++aFailures;
    }
}

void TestOpaqueStorage( int& aFailures ) {
    struct Payload {
        int* myDestroyed = nullptr;
        int  myValue     = 0;

        Payload( int* aDestroyed, int aValue ) noexcept : myDestroyed( aDestroyed ), myValue( aValue ) {}
        Payload( Payload&& aOther ) noexcept : myDestroyed( aOther.myDestroyed ), myValue( aOther.myValue ) {
            aOther.myDestroyed = nullptr;
        }
        ~Payload() {
            if ( myDestroyed != nullptr ) {
                ++( *myDestroyed );
            }
        }
    };

    int                        destroyCount = 0;
    Rhi_OpaqueStorage< 32, 8 > a;
    Rhi_OpaqueStorage< 32, 8 > b;
    Expect( aFailures, !a.IsValid(), "Rhi_OpaqueStorage starts invalid" );

    a.Emplace< Payload >( &destroyCount, 42 );
    Expect( aFailures, a.IsValid() && a.Get< Payload >().myValue == 42, "Rhi_OpaqueStorage Emplace constructs in-place" );

    b.MoveFrom< Payload >( a );
    Expect( aFailures, !a.IsValid() && b.IsValid() && b.Get< Payload >().myValue == 42, "Rhi_OpaqueStorage MoveFrom transfers ownership" );
    Expect( aFailures, destroyCount == 0, "Rhi_OpaqueStorage MoveFrom does not double-destroy moved payload" );

    b.Destroy< Payload >();
    Expect( aFailures, !b.IsValid() && destroyCount == 1, "Rhi_OpaqueStorage Destroy invokes destructor once" );
}

void TestTimestampDeltaMath( int& aFailures ) {
    // 64-bit counter, 1 ns period -> 1,000,000 ticks = 1.0 ms.
    const double ms64 = Rhi_ComputeTimestampDeltaMs( 100, 1'000'100, 1.0f, 64 );
    Expect( aFailures, std::abs( ms64 - 1.0 ) < 1e-6, "Rhi_ComputeTimestampDeltaMs 64-bit delta" );

    // 36-bit wrap-around: (2^36 - 10) -> 90 = 100 ticks at 10 ns/tick = 0.001 ms.
    const uint64_t nearMax = ( uint64_t{ 1 } << 36 ) - 10u;
    const double   msWrap  = Rhi_ComputeTimestampDeltaMs( nearMax, 90, 10.0f, 36 );
    Expect( aFailures, std::abs( msWrap - 0.001 ) < 1e-6, "Rhi_ComputeTimestampDeltaMs 36-bit wrap-around" );

    Expect( aFailures, Rhi_ComputeTimestampDeltaMs( 0, 100, 0.0f, 64 ) == 0.0, "Rhi_ComputeTimestampDeltaMs zero period returns 0" );
}

void TestInstanceDeviceQueuesFenceAndQuery( int& aFailures ) {
    Rhi_InstanceDesc instDesc{};
    instDesc.myAppName          = "Sirius RhiTests";
    instDesc.myEnableValidation = false;

    Rhi_Instance instance;
    if ( !instance.Init( instDesc ) ) {
        std::cout << "[SKIP] RhiTests_PhaseA: Vulkan 1.4 loader unavailable on this runner.\n";
        return;
    }
    Expect( aFailures, instance.IsValid(), "Rhi_Instance valid after Init" );
    Expect( aFailures, instance.GetLoaderApiVersion() != 0 && instance.GetRequestedApiVersion() != 0, "Rhi_Instance reports non-zero API versions" );

    const std::vector< Rhi_AdapterInfo > adapters = instance.EnumerateAdapters();
    const uint32_t                       bestIdx  = instance.SelectBestAdapterIndex();
    if ( adapters.empty() || bestIdx >= adapters.size() ) {
        std::cout << "[SKIP] RhiTests_PhaseA: no Vulkan 1.4 GPU adapter on this runner.\n";
        return;
    }

    // Move-construct Rhi_Instance and verify ownership transfer.
    Rhi_Instance movedInstance = std::move( instance );
    Expect( aFailures, !instance.IsValid() && movedInstance.IsValid(), "Rhi_Instance move transfers validity" );

    Rhi_DeviceDesc devDesc{};
    devDesc.myAdapterIndex     = bestIdx;
    devDesc.myRequireSwapChain = false;
    devDesc.myDebugName        = "RhiTests.Device";

    Rhi_Device device;
    if ( !device.Init( movedInstance, devDesc ) ) {
        Expect( aFailures, false, "Rhi_Device::Init headless logical device succeeds" );
        return;
    }
    Expect( aFailures, device.IsV2Valid() && static_cast< bool >( device ), "Rhi_Device valid after Init" );

    const Rhi_DeviceCapabilities& caps = device.GetCapabilities();
    Expect( aFailures, caps.myDeviceApiVersion != 0 && caps.myMaxPushConstantsSize >= 128, "Rhi_DeviceCapabilities populated" );

    // All three queue roles must resolve to valid queues (dedicated or graphics fallback).
    Rhi_Queue& gfxQ     = device.GetQueue( Rhi_QueueType::Graphics );
    Rhi_Queue& computeQ = device.GetQueue( Rhi_QueueType::Compute );
    Rhi_Queue& copyQ    = device.GetQueue( Rhi_QueueType::Copy );
    Expect( aFailures, gfxQ.IsValid() && gfxQ.GetType() == Rhi_QueueType::Graphics, "Graphics Rhi_Queue valid" );
    Expect( aFailures, computeQ.IsValid() && computeQ.GetType() == Rhi_QueueType::Compute, "Compute Rhi_Queue valid" );
    Expect( aFailures, copyQ.IsValid() && copyQ.GetType() == Rhi_QueueType::Copy, "Copy Rhi_Queue valid" );
    Expect( aFailures, device.HasDedicatedQueue( Rhi_QueueType::Compute ) == computeQ.IsDedicated(), "Dedicated compute capability matches queue" );
    Expect( aFailures, device.HasDedicatedQueue( Rhi_QueueType::Copy ) == copyQ.IsDedicated(), "Dedicated copy capability matches queue" );

    // Timeline fence: host signal + GPU queue signal + chained wait/signal + deletion queue (Vulkan 1.4 core).
    Rhi_TimelineFence fence = device.CreateTimelineFence( 0, "RhiTests.Timeline" );
    Expect( aFailures, fence.IsValid(), "Rhi_Device::CreateTimelineFence returns valid fence" );
    Expect( aFailures, fence.CompletedValue() == 0, "Rhi_TimelineFence starts at initial value 0" );
    const uint64_t v1 = fence.AcquireNextValue();
    Expect( aFailures, v1 == 1, "Rhi_TimelineFence AcquireNextValue monotonic" );
    Expect( aFailures, fence.SignalHost( v1 ), "Rhi_TimelineFence SignalHost succeeds" );
    Expect( aFailures, fence.CompletedValue() >= v1 && fence.Wait( v1 ), "Rhi_TimelineFence host signal observable" );

    const uint64_t v2 = fence.AcquireNextValue();
    Expect( aFailures, gfxQ.Signal( fence, v2 ), "Rhi_Queue::Signal submits timeline signal" );
    Expect( aFailures, fence.Wait( v2 ), "Rhi_TimelineFence Wait observes GPU signal" );
    Expect( aFailures, fence.CompletedValue() >= v2, "Rhi_TimelineFence CompletedValue reaches GPU signal" );

    // Chained GPU wait (v2) -> signal (v3) on Compute queue.
    const uint64_t  v3 = fence.AcquireNextValue();
    Rhi_FenceWait   waitDesc{ &fence, v2, Rhi_PipelineStage::AllCommands };
    Rhi_FenceSignal sigDesc{ &fence, v3, Rhi_PipelineStage::AllCommands };
    Rhi_SubmitBatch batch{};
    batch.myWaits       = &waitDesc;
    batch.myWaitCount   = 1;
    batch.mySignals     = &sigDesc;
    batch.mySignalCount = 1;
    Expect( aFailures, computeQ.Submit( batch ), "Rhi_Queue::Submit chained timeline wait/signal succeeds" );
    Expect( aFailures, fence.Wait( v3 ) && fence.CompletedValue() >= v3, "Chained timeline submit completes" );

    // RhiUtil_DeletionQueue bound to Rhi_TimelineFence.
    RhiUtil_DeletionQueue delQ;
    int                   retiredTag = 0;
    const uint64_t        v4         = fence.AcquireNextValue();
    delQ.Retire( v4, [ &retiredTag ]() { retiredTag = 4; } );
    delQ.Collect( fence );
    Expect( aFailures, retiredTag == 0 && delQ.PendingCount() == 1, "RhiUtil_DeletionQueue holds entry before GPU reaches v4" );
    Expect( aFailures, copyQ.Signal( fence, v4 ) && fence.Wait( v4 ), "Copy queue signals v4" );
    delQ.Collect( fence );
    Expect( aFailures, retiredTag == 4 && delQ.PendingCount() == 0, "RhiUtil_DeletionQueue collects entry once fence reaches v4" );

    // QueryPool + RhiUtil_GpuProfiler contracts.
    Rhi_QueryPoolDesc qDesc{};
    qDesc.myType            = Rhi_QueryType::Timestamp;
    qDesc.myQueryCount      = 4;
    qDesc.myDebugName       = "RhiTests.Timestamps";
    Rhi_QueryPool queryPool = device.CreateQueryPool( qDesc );
    Expect( aFailures, queryPool.IsValid() && queryPool.GetQueryCount() == 4 && queryPool.GetType() == Rhi_QueryType::Timestamp, "Rhi_QueryPool timestamp create" );

    Rhi_QueryTimestampResult rawResults[ 4 ]{};
    Expect( aFailures, queryPool.ReadTimestampResults( 0, 4, rawResults ), "Rhi_QueryPool non-blocking read succeeds" );
    Expect( aFailures, !queryPool.ReadTimestampResults( 2, 4, rawResults ), "Rhi_QueryPool out-of-range read fails closed" );

    RhiUtil_GpuProfiler profiler;
    if ( caps.myTimestampQueries ) {
        Expect( aFailures, profiler.Init( device, 2, 4 ), "RhiUtil_GpuProfiler Init succeeds when timestamps supported" );
        Expect( aFailures, profiler.IsEnabled() && profiler.GetFrameQueryPool( 0 ) != nullptr && profiler.GetFrameQueryPool( 1 ) != nullptr,
                "RhiUtil_GpuProfiler allocates per-frame query pools" );
        Expect( aFailures, profiler.GetFrameQueryPool( 2 ) == nullptr, "RhiUtil_GpuProfiler out-of-range frame returns null" );
        profiler.MarkFrameBegin( 0 );
        profiler.MarkPassWritten( 0, 0 );
        profiler.MarkFrameEnd( 0 );
        float                 frameMs = 0.0f;
        RhiUtil_GpuPassSample samples[ 4 ]{};
        uint32_t              sampleCount = 0;
        // No GPU writes were submitted; ResolveFrame must not stall and returns false.
        Expect( aFailures, !profiler.ResolveFrame( 0, frameMs, samples, 4, sampleCount ), "RhiUtil_GpuProfiler ResolveFrame non-blocking when unwritten" );
        profiler.Shutdown();
        Expect( aFailures, !profiler.IsEnabled(), "RhiUtil_GpuProfiler Shutdown disables profiler" );
    }

    // SwapChain without surface must fail closed cleanly.
    Rhi_SwapChainDesc invalidSwapDesc{};
    Rhi_SwapChain     invalidSwap = device.CreateSwapChain( invalidSwapDesc );
    Expect( aFailures, !invalidSwap.IsValid(), "Rhi_Device::CreateSwapChain without surface fails closed" );

    Expect( aFailures, device.WaitIdle(), "Rhi_Device::WaitIdle succeeds" );

    // Destroy children before device, device before instance (RAII also enforces reverse declaration order).
    queryPool.Shutdown();
    fence.Shutdown();
    device.Shutdown();
    Expect( aFailures, !device.IsV2Valid(), "Rhi_Device::Shutdown clears validity" );
    movedInstance.Shutdown();
    Expect( aFailures, !movedInstance.IsValid(), "Rhi_Instance::Shutdown clears validity" );
}

}  // namespace

void RunRhiPhaseATests( int& aFailures ) {
    TestOpaqueStorage( aFailures );
    TestTimestampDeltaMath( aFailures );
    TestInstanceDeviceQueuesFenceAndQuery( aFailures );
}
