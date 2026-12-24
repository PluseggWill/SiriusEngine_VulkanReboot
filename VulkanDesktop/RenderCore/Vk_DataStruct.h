#pragma once
#include <deque>
#include <functional>
#include <optional>

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

// Queue family indices mirrored from Rhi_Device for transitional RenderCore command pools.
struct Vk_QueueFamilyIndices {
    std::optional< uint32_t > myGraphicsFamily;
    std::optional< uint32_t > myComputeFamily;
    std::optional< uint32_t > myTransferFamily;
};

// Deferred destruction: push lambdas at create time, flush in reverse order (FILO).
struct Vk_DeletionQueue {
    std::deque< std::function< void() > > myDeletors;

    void pushFunction( std::function< void() >&& aFunction ) {
        myDeletors.push_back( std::move( aFunction ) );
    }

    void flush() {
        for ( auto it = myDeletors.rbegin(); it != myDeletors.rend(); ++it ) {
            ( *it )();
        }
        myDeletors.clear();
    }
};
