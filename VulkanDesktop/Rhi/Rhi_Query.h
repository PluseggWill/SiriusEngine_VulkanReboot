#pragma once

#include "Rhi_Storage.h"
#include "Rhi_Types.h"

#include <cstdint>

// Module: Rhi_Query — GPU query pools for non-blocking timestamp and pipeline stats (zero vulkan.h).

struct Rhi_QueryPoolDesc {
    Rhi_QueryType myType       = Rhi_QueryType::Timestamp;
    uint32_t      myQueryCount = 0;
    const char*   myDebugName  = nullptr;
};

struct Rhi_QueryTimestampResult {
    uint64_t myTimestamp    = 0;
    uint64_t myAvailability = 0;
};

// Pure wrap-around-safe conversion from raw GPU timestamp ticks to milliseconds.
[[nodiscard]] double Rhi_ComputeTimestampDeltaMs( uint64_t aBegin, uint64_t anEnd, float aTimestampPeriodNs, uint32_t aValidBits ) noexcept;

class Rhi_QueryPool {
public:
    static constexpr size_t kStorageSize  = 64;
    static constexpr size_t kStorageAlign = 8;

    Rhi_QueryPool() = default;
    ~Rhi_QueryPool();

    Rhi_QueryPool( const Rhi_QueryPool& )            = delete;
    Rhi_QueryPool& operator=( const Rhi_QueryPool& ) = delete;
    Rhi_QueryPool( Rhi_QueryPool&& aOther ) noexcept;
    Rhi_QueryPool& operator=( Rhi_QueryPool&& aOther ) noexcept;

    void Shutdown();

    [[nodiscard]] bool IsValid() const noexcept {
        return myStorage.IsValid();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return IsValid();
    }

    [[nodiscard]] Rhi_QueryType GetType() const;
    [[nodiscard]] uint32_t      GetQueryCount() const;

    // Non-blocking read of 64-bit timestamp + availability pairs.
    // Returns true if the query call succeeded (including partial availability);
    // returns false only on invalid parameters or a backend device error.
    [[nodiscard]] bool ReadTimestampResults( uint32_t aFirstQuery, uint32_t aQueryCount, Rhi_QueryTimestampResult* aOutResults ) const;

    void SetDebugName( const char* aName );

    Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() noexcept {
        return myStorage;
    }
    const Rhi_OpaqueStorage< kStorageSize, kStorageAlign >& Storage() const noexcept {
        return myStorage;
    }

private:
    Rhi_OpaqueStorage< kStorageSize, kStorageAlign > myStorage;
};
