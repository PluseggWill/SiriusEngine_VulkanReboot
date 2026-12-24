#pragma once

#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

// Module: Rhi_Storage — zero-overhead Fast-PImpl inline storage for backend objects.
//
// Keeps backend headers (e.g. <vulkan/vulkan.h>) out of Rhi/ and Gfx/ while
// avoiding virtual dispatch, heap allocation, and handle-table lookups.
// Each backend .cpp verifies sizeof/alignof via static_assert at Emplace time.
template < size_t kSize, size_t kAlign = alignof( std::max_align_t ) > class Rhi_OpaqueStorage {
public:
    static constexpr size_t kCapacity  = kSize;
    static constexpr size_t kAlignment = kAlign;

    Rhi_OpaqueStorage()                                      = default;
    Rhi_OpaqueStorage( const Rhi_OpaqueStorage& )            = delete;
    Rhi_OpaqueStorage& operator=( const Rhi_OpaqueStorage& ) = delete;
    Rhi_OpaqueStorage( Rhi_OpaqueStorage&& )                 = delete;
    Rhi_OpaqueStorage& operator=( Rhi_OpaqueStorage&& )      = delete;

    [[nodiscard]] bool IsValid() const noexcept {
        return myValid;
    }

    template < typename T, typename... TArgs > T& Emplace( TArgs&&... someArgs ) {
        static_assert( sizeof( T ) <= kSize, "Rhi_OpaqueStorage capacity too small for backend impl." );
        static_assert( alignof( T ) <= kAlign, "Rhi_OpaqueStorage alignment too small for backend impl." );
        static_assert( alignof( T ) <= alignof( Rhi_OpaqueStorage ), "Rhi_OpaqueStorage object alignment mismatch." );
        Destroy< T >();
        T* ptr  = ::new ( static_cast< void* >( myBytes ) ) T( std::forward< TArgs >( someArgs )... );
        myValid = true;
        return *ptr;
    }

    template < typename T > void Destroy() noexcept {
        static_assert( sizeof( T ) <= kSize, "Rhi_OpaqueStorage capacity too small for backend impl." );
        static_assert( alignof( T ) <= kAlign, "Rhi_OpaqueStorage alignment too small for backend impl." );
        if ( myValid ) {
            Get< T >().~T();
            myValid = false;
        }
    }

    template < typename T > void MoveFrom( Rhi_OpaqueStorage& aOther ) noexcept {
        static_assert( sizeof( T ) <= kSize, "Rhi_OpaqueStorage capacity too small for backend impl." );
        static_assert( alignof( T ) <= kAlign, "Rhi_OpaqueStorage alignment too small for backend impl." );
        static_assert( std::is_nothrow_move_constructible_v< T >, "Backend impl stored in Rhi_OpaqueStorage must be nothrow move-constructible." );
        if ( this == &aOther ) {
            return;
        }
        Destroy< T >();
        if ( aOther.myValid ) {
            ::new ( static_cast< void* >( myBytes ) ) T( std::move( aOther.Get< T >() ) );
            myValid = true;
            aOther.Destroy< T >();
        }
    }

    template < typename T > [[nodiscard]] T& Get() noexcept {
        static_assert( sizeof( T ) <= kSize, "Rhi_OpaqueStorage capacity too small for backend impl." );
        static_assert( alignof( T ) <= kAlign, "Rhi_OpaqueStorage alignment too small for backend impl." );
        return *std::launder( reinterpret_cast< T* >( myBytes ) );
    }

    template < typename T > [[nodiscard]] const T& Get() const noexcept {
        static_assert( sizeof( T ) <= kSize, "Rhi_OpaqueStorage capacity too small for backend impl." );
        static_assert( alignof( T ) <= kAlign, "Rhi_OpaqueStorage alignment too small for backend impl." );
        return *std::launder( reinterpret_cast< const T* >( myBytes ) );
    }

private:
    alignas( kAlign ) std::byte myBytes[ kSize ]{};
    bool myValid = false;
};
