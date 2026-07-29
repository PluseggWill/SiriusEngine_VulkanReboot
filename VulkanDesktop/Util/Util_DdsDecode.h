#pragma once

#include <cstdint>
#include <string>
#include <vector>

// CPU DDS parse → contiguous BC (or reject). No Vulkan types — usable from MeshImport too.
enum class Util_BcFormat : uint8_t {
    Bc1Unorm = 0,
    Bc1Srgb,
    Bc2Unorm,
    Bc2Srgb,
    Bc3Unorm,
    Bc3Srgb,
    Bc4Unorm,
    Bc4Snorm,
    Bc5Unorm,
    Bc5Snorm,
    Bc6HUf16,
    Bc6HSf16,
    Bc7Unorm,
    Bc7Srgb,
};

struct Util_DecodedBcImage {
    std::vector< uint8_t > myData;  // mip0..mipN contiguous
    uint32_t               myWidth    = 0;
    uint32_t               myHeight   = 0;
    uint32_t               myMipCount = 0;
    Util_BcFormat          myFormat   = Util_BcFormat::Bc1Unorm;

    bool IsValid() const {
        return !myData.empty() && myWidth > 0 && myHeight > 0 && myMipCount > 0;
    }
};

namespace UtilDdsDecode {

[[nodiscard]] uint32_t BlockBytes( Util_BcFormat aFormat );
[[nodiscard]] uint32_t MipWidth( uint32_t aBaseWidth, uint32_t aMip );
[[nodiscard]] uint32_t MipHeight( uint32_t aBaseHeight, uint32_t aMip );
[[nodiscard]] size_t   MipByteSize( uint32_t aWidth, uint32_t aHeight, Util_BcFormat aFormat );

// True when basename suggests linear data (normals / ORM / masks) → prefer UNORM over SRGB for color BCs.
[[nodiscard]] bool PathSuggestsLinear( const std::string& aPath );

// Parses a DDS file from disk. aPreferSrgb applies to BC1/2/3/7 when DX10 does not force a variant.
[[nodiscard]] bool LoadBcFromFile( const std::string& aResolvedPath, Util_DecodedBcImage& aOut, bool aPreferSrgb );

// Peek width/height/format without loading full payload (MeshImport resize decisions).
[[nodiscard]] bool PeekHeader( const std::string& aResolvedPath, uint32_t& aWidthOut, uint32_t& aHeightOut, Util_BcFormat& aFormatOut, bool aPreferSrgb );

[[nodiscard]] const char* FormatName( Util_BcFormat aFormat );

}  // namespace UtilDdsDecode
