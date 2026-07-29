// Module: Util_DdsDecode — DDS → BC mip payload (legacy FourCC + DX10).
#include "Util_DdsDecode.h"

#include "Util_Logger.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <string>

namespace {

constexpr uint32_t kDdsMagic           = 0x20534444u;  // "DDS "
constexpr uint32_t kDdsHeaderSize      = 124u;
constexpr uint32_t kDdsPixelformatSize = 32u;
constexpr uint32_t kDdsDx10HeaderSize  = 20u;

constexpr uint32_t kDdpfFourcc      = 0x00000004u;
constexpr uint32_t kDdsdMipmapCount = 0x00020000u;

constexpr uint32_t FourCC( char a, char b, char c, char d ) {
    return static_cast< uint32_t >( static_cast< uint8_t >( a ) ) | ( static_cast< uint32_t >( static_cast< uint8_t >( b ) ) << 8 )
           | ( static_cast< uint32_t >( static_cast< uint8_t >( c ) ) << 16 ) | ( static_cast< uint32_t >( static_cast< uint8_t >( d ) ) << 24 );
}

// DXGI_FORMAT values used by DDS_HEADER_DXT10.
enum DxgiFormat : uint32_t {
    kDxgiBc1Typeless  = 70,
    kDxgiBc1Unorm     = 71,
    kDxgiBc1UnormSrgb = 72,
    kDxgiBc2Typeless  = 73,
    kDxgiBc2Unorm     = 74,
    kDxgiBc2UnormSrgb = 75,
    kDxgiBc3Typeless  = 76,
    kDxgiBc3Unorm     = 77,
    kDxgiBc3UnormSrgb = 78,
    kDxgiBc4Typeless  = 79,
    kDxgiBc4Unorm     = 80,
    kDxgiBc4Snorm     = 81,
    kDxgiBc5Typeless  = 82,
    kDxgiBc5Unorm     = 83,
    kDxgiBc5Snorm     = 84,
    kDxgiBc6HTypeless = 94,
    kDxgiBc6HUf16     = 95,
    kDxgiBc6HSf16     = 96,
    kDxgiBc7Typeless  = 97,
    kDxgiBc7Unorm     = 98,
    kDxgiBc7UnormSrgb = 99,
};

#pragma pack( push, 1 )
struct DdsPixelFormat {
    uint32_t mySize        = 0;
    uint32_t myFlags       = 0;
    uint32_t myFourCC      = 0;
    uint32_t myRgbBitCount = 0;
    uint32_t myRBitMask    = 0;
    uint32_t myGBitMask    = 0;
    uint32_t myBBitMask    = 0;
    uint32_t myABitMask    = 0;
};

struct DdsHeader {
    uint32_t       mySize              = 0;
    uint32_t       myFlags             = 0;
    uint32_t       myHeight            = 0;
    uint32_t       myWidth             = 0;
    uint32_t       myPitchOrLinearSize = 0;
    uint32_t       myDepth             = 0;
    uint32_t       myMipMapCount       = 0;
    uint32_t       myReserved1[ 11 ]{};
    DdsPixelFormat myPixelFormat{};
    uint32_t       myCaps      = 0;
    uint32_t       myCaps2     = 0;
    uint32_t       myCaps3     = 0;
    uint32_t       myCaps4     = 0;
    uint32_t       myReserved2 = 0;
};

struct DdsHeaderDx10 {
    uint32_t myDxgiFormat        = 0;
    uint32_t myResourceDimension = 0;
    uint32_t myMiscFlag          = 0;
    uint32_t myArraySize         = 0;
    uint32_t myMiscFlags2        = 0;
};
#pragma pack( pop )

static_assert( sizeof( DdsPixelFormat ) == kDdsPixelformatSize, "DDS_PIXELFORMAT size" );
static_assert( sizeof( DdsHeader ) == kDdsHeaderSize, "DDS_HEADER size" );
static_assert( sizeof( DdsHeaderDx10 ) == kDdsDx10HeaderSize, "DDS_HEADER_DXT10 size" );

bool ReadExact( std::ifstream& aFile, void* aDst, size_t aBytes ) {
    aFile.read( reinterpret_cast< char* >( aDst ), static_cast< std::streamsize >( aBytes ) );
    return static_cast< size_t >( aFile.gcount() ) == aBytes;
}

bool IsColorBc( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Unorm:
    case Util_BcFormat::Bc1Srgb:
    case Util_BcFormat::Bc2Unorm:
    case Util_BcFormat::Bc2Srgb:
    case Util_BcFormat::Bc3Unorm:
    case Util_BcFormat::Bc3Srgb:
    case Util_BcFormat::Bc7Unorm:
    case Util_BcFormat::Bc7Srgb:
        return true;
    default:
        return false;
    }
}

Util_BcFormat ToSrgbVariant( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Unorm:
        return Util_BcFormat::Bc1Srgb;
    case Util_BcFormat::Bc2Unorm:
        return Util_BcFormat::Bc2Srgb;
    case Util_BcFormat::Bc3Unorm:
        return Util_BcFormat::Bc3Srgb;
    case Util_BcFormat::Bc7Unorm:
        return Util_BcFormat::Bc7Srgb;
    default:
        return aFormat;
    }
}

Util_BcFormat ToUnormVariant( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Srgb:
        return Util_BcFormat::Bc1Unorm;
    case Util_BcFormat::Bc2Srgb:
        return Util_BcFormat::Bc2Unorm;
    case Util_BcFormat::Bc3Srgb:
        return Util_BcFormat::Bc3Unorm;
    case Util_BcFormat::Bc7Srgb:
        return Util_BcFormat::Bc7Unorm;
    default:
        return aFormat;
    }
}

bool MapDxgi( uint32_t aDxgi, Util_BcFormat& aOut, bool aPreferSrgb ) {
    switch ( aDxgi ) {
    case kDxgiBc1Typeless:
        aOut = aPreferSrgb ? Util_BcFormat::Bc1Srgb : Util_BcFormat::Bc1Unorm;
        return true;
    case kDxgiBc1Unorm:
        aOut = Util_BcFormat::Bc1Unorm;
        return true;
    case kDxgiBc1UnormSrgb:
        aOut = Util_BcFormat::Bc1Srgb;
        return true;
    case kDxgiBc2Typeless:
        aOut = aPreferSrgb ? Util_BcFormat::Bc2Srgb : Util_BcFormat::Bc2Unorm;
        return true;
    case kDxgiBc2Unorm:
        aOut = Util_BcFormat::Bc2Unorm;
        return true;
    case kDxgiBc2UnormSrgb:
        aOut = Util_BcFormat::Bc2Srgb;
        return true;
    case kDxgiBc3Typeless:
        aOut = aPreferSrgb ? Util_BcFormat::Bc3Srgb : Util_BcFormat::Bc3Unorm;
        return true;
    case kDxgiBc3Unorm:
        aOut = Util_BcFormat::Bc3Unorm;
        return true;
    case kDxgiBc3UnormSrgb:
        aOut = Util_BcFormat::Bc3Srgb;
        return true;
    case kDxgiBc4Typeless:
    case kDxgiBc4Unorm:
        aOut = Util_BcFormat::Bc4Unorm;
        return true;
    case kDxgiBc4Snorm:
        aOut = Util_BcFormat::Bc4Snorm;
        return true;
    case kDxgiBc5Typeless:
    case kDxgiBc5Unorm:
        aOut = Util_BcFormat::Bc5Unorm;
        return true;
    case kDxgiBc5Snorm:
        aOut = Util_BcFormat::Bc5Snorm;
        return true;
    case kDxgiBc6HTypeless:
    case kDxgiBc6HUf16:
        aOut = Util_BcFormat::Bc6HUf16;
        return true;
    case kDxgiBc6HSf16:
        aOut = Util_BcFormat::Bc6HSf16;
        return true;
    case kDxgiBc7Typeless:
        aOut = aPreferSrgb ? Util_BcFormat::Bc7Srgb : Util_BcFormat::Bc7Unorm;
        return true;
    case kDxgiBc7Unorm:
        aOut = Util_BcFormat::Bc7Unorm;
        return true;
    case kDxgiBc7UnormSrgb:
        aOut = Util_BcFormat::Bc7Srgb;
        return true;
    default:
        return false;
    }
}

bool MapFourCC( uint32_t aFourCC, Util_BcFormat& aOut, bool aPreferSrgb ) {
    if ( aFourCC == FourCC( 'D', 'X', 'T', '1' ) ) {
        aOut = aPreferSrgb ? Util_BcFormat::Bc1Srgb : Util_BcFormat::Bc1Unorm;
        return true;
    }
    if ( aFourCC == FourCC( 'D', 'X', 'T', '2' ) || aFourCC == FourCC( 'D', 'X', 'T', '3' ) ) {
        aOut = aPreferSrgb ? Util_BcFormat::Bc2Srgb : Util_BcFormat::Bc2Unorm;
        return true;
    }
    if ( aFourCC == FourCC( 'D', 'X', 'T', '4' ) || aFourCC == FourCC( 'D', 'X', 'T', '5' ) ) {
        aOut = aPreferSrgb ? Util_BcFormat::Bc3Srgb : Util_BcFormat::Bc3Unorm;
        return true;
    }
    if ( aFourCC == FourCC( 'A', 'T', 'I', '1' ) || aFourCC == FourCC( 'B', 'C', '4', 'U' ) ) {
        aOut = Util_BcFormat::Bc4Unorm;
        return true;
    }
    if ( aFourCC == FourCC( 'B', 'C', '4', 'S' ) ) {
        aOut = Util_BcFormat::Bc4Snorm;
        return true;
    }
    if ( aFourCC == FourCC( 'A', 'T', 'I', '2' ) || aFourCC == FourCC( 'B', 'C', '5', 'U' ) ) {
        aOut = Util_BcFormat::Bc5Unorm;
        return true;
    }
    if ( aFourCC == FourCC( 'B', 'C', '5', 'S' ) ) {
        aOut = Util_BcFormat::Bc5Snorm;
        return true;
    }
    return false;
}

bool ApplySrgbPreference( Util_BcFormat& aFormat, bool aPreferSrgb ) {
    if ( !IsColorBc( aFormat ) ) {
        return true;
    }
    aFormat = aPreferSrgb ? ToSrgbVariant( ToUnormVariant( aFormat ) ) : ToUnormVariant( aFormat );
    return true;
}

size_t TotalPayloadBytes( uint32_t aWidth, uint32_t aHeight, uint32_t aMipCount, Util_BcFormat aFormat ) {
    size_t total = 0;
    for ( uint32_t mip = 0; mip < aMipCount; ++mip ) {
        total += UtilDdsDecode::MipByteSize( UtilDdsDecode::MipWidth( aWidth, mip ), UtilDdsDecode::MipHeight( aHeight, mip ), aFormat );
    }
    return total;
}

struct ParsedHeader {
    uint32_t      myWidth      = 0;
    uint32_t      myHeight     = 0;
    uint32_t      myMipCount   = 0;
    Util_BcFormat myFormat     = Util_BcFormat::Bc1Unorm;
    size_t        myDataOffset = 0;
};

bool ParseHeaders( std::ifstream& aFile, bool aPreferSrgb, ParsedHeader& aOut, std::string& aError ) {
    uint32_t magic = 0;
    if ( !ReadExact( aFile, &magic, sizeof( magic ) ) || magic != kDdsMagic ) {
        aError = "not a DDS file (bad magic)";
        return false;
    }

    DdsHeader header{};
    if ( !ReadExact( aFile, &header, sizeof( header ) ) ) {
        aError = "truncated DDS header";
        return false;
    }
    if ( header.mySize != kDdsHeaderSize || header.myPixelFormat.mySize != kDdsPixelformatSize ) {
        aError = "unexpected DDS header sizes";
        return false;
    }
    if ( header.myWidth == 0 || header.myHeight == 0 ) {
        aError = "DDS width/height is zero";
        return false;
    }

    uint32_t mipCount = 1;
    if ( ( header.myFlags & kDdsdMipmapCount ) != 0u && header.myMipMapCount > 1u ) {
        mipCount = header.myMipMapCount;
    }

    Util_BcFormat format     = Util_BcFormat::Bc1Unorm;
    size_t        dataOffset = sizeof( magic ) + sizeof( header );

    if ( ( header.myPixelFormat.myFlags & kDdpfFourcc ) == 0u ) {
        aError = "DDS is not FourCC/BC compressed (uncompressed DDS not supported)";
        return false;
    }

    if ( header.myPixelFormat.myFourCC == FourCC( 'D', 'X', '1', '0' ) ) {
        DdsHeaderDx10 dx10{};
        if ( !ReadExact( aFile, &dx10, sizeof( dx10 ) ) ) {
            aError = "truncated DX10 header";
            return false;
        }
        dataOffset += sizeof( dx10 );
        if ( dx10.myArraySize > 1u ) {
            aError = "DDS array textures not supported";
            return false;
        }
        // D3D10_RESOURCE_DIMENSION_TEXTURE2D == 3
        if ( dx10.myResourceDimension != 0u && dx10.myResourceDimension != 3u ) {
            aError = "DDS resource dimension is not 2D";
            return false;
        }
        if ( !MapDxgi( dx10.myDxgiFormat, format, aPreferSrgb ) ) {
            aError = "unsupported DXGI BC format " + std::to_string( dx10.myDxgiFormat );
            return false;
        }
    }
    else if ( !MapFourCC( header.myPixelFormat.myFourCC, format, aPreferSrgb ) ) {
        aError = "unsupported DDS FourCC";
        return false;
    }
    else {
        ApplySrgbPreference( format, aPreferSrgb );
    }

    aOut.myWidth      = header.myWidth;
    aOut.myHeight     = header.myHeight;
    aOut.myMipCount   = mipCount;
    aOut.myFormat     = format;
    aOut.myDataOffset = dataOffset;
    return true;
}

}  // namespace

uint32_t UtilDdsDecode::BlockBytes( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Unorm:
    case Util_BcFormat::Bc1Srgb:
    case Util_BcFormat::Bc4Unorm:
    case Util_BcFormat::Bc4Snorm:
        return 8u;
    default:
        return 16u;
    }
}

uint32_t UtilDdsDecode::MipWidth( uint32_t aBaseWidth, uint32_t aMip ) {
    return std::max( 1u, aBaseWidth >> aMip );
}

uint32_t UtilDdsDecode::MipHeight( uint32_t aBaseHeight, uint32_t aMip ) {
    return std::max( 1u, aBaseHeight >> aMip );
}

size_t UtilDdsDecode::MipByteSize( uint32_t aWidth, uint32_t aHeight, Util_BcFormat aFormat ) {
    const uint32_t blocksW = ( aWidth + 3u ) / 4u;
    const uint32_t blocksH = ( aHeight + 3u ) / 4u;
    return static_cast< size_t >( blocksW ) * static_cast< size_t >( blocksH ) * static_cast< size_t >( BlockBytes( aFormat ) );
}

bool UtilDdsDecode::PathSuggestsLinear( const std::string& aPath ) {
    std::string lower = aPath;
    for ( char& c : lower ) {
        c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
    }
    static const char* kTokens[] = {
        "normal", "_nrm", "nrm_", "orm", "metal", "rough", "ao_", "_ao", "occlusion", "mask", "gloss", "height", "bump", "spec", "emissive_mask"
    };
    for ( const char* token : kTokens ) {
        if ( lower.find( token ) != std::string::npos ) {
            return true;
        }
    }
    return false;
}

bool UtilDdsDecode::LoadBcFromFile( const std::string& aResolvedPath, Util_DecodedBcImage& aOut, bool aPreferSrgb ) {
    aOut = {};
    std::ifstream file( aResolvedPath, std::ios::binary );
    if ( !file ) {
        UtilLogger::Error( "IMAGE", "Failed to open DDS: " + aResolvedPath );
        return false;
    }

    ParsedHeader parsed{};
    std::string  error;
    if ( !ParseHeaders( file, aPreferSrgb, parsed, error ) ) {
        UtilLogger::Error( "IMAGE", "DDS parse failed (" + error + "): " + aResolvedPath );
        return false;
    }

    const size_t payloadBytes = TotalPayloadBytes( parsed.myWidth, parsed.myHeight, parsed.myMipCount, parsed.myFormat );
    aOut.myData.resize( payloadBytes );
    file.seekg( static_cast< std::streamoff >( parsed.myDataOffset ), std::ios::beg );
    if ( !ReadExact( file, aOut.myData.data(), payloadBytes ) ) {
        // Some writers omit trailing mips; accept if at least mip0 present.
        file.clear();
        file.seekg( 0, std::ios::end );
        const auto fileSize = static_cast< size_t >( file.tellg() );
        if ( fileSize <= parsed.myDataOffset ) {
            UtilLogger::Error( "IMAGE", "DDS payload missing: " + aResolvedPath );
            aOut = {};
            return false;
        }
        const size_t available = fileSize - parsed.myDataOffset;
        const size_t mip0Size  = MipByteSize( parsed.myWidth, parsed.myHeight, parsed.myFormat );
        if ( available < mip0Size ) {
            UtilLogger::Error( "IMAGE", "DDS payload truncated: " + aResolvedPath );
            aOut = {};
            return false;
        }
        uint32_t usableMips = 0;
        size_t   need       = 0;
        for ( uint32_t mip = 0; mip < parsed.myMipCount; ++mip ) {
            const size_t mipBytes = MipByteSize( MipWidth( parsed.myWidth, mip ), MipHeight( parsed.myHeight, mip ), parsed.myFormat );
            if ( need + mipBytes > available ) {
                break;
            }
            need += mipBytes;
            ++usableMips;
        }
        if ( usableMips == 0u ) {
            UtilLogger::Error( "IMAGE", "DDS has no complete mip levels: " + aResolvedPath );
            aOut = {};
            return false;
        }
        aOut.myData.resize( need );
        file.seekg( static_cast< std::streamoff >( parsed.myDataOffset ), std::ios::beg );
        if ( !ReadExact( file, aOut.myData.data(), need ) ) {
            UtilLogger::Error( "IMAGE", "DDS payload read failed: " + aResolvedPath );
            aOut = {};
            return false;
        }
        parsed.myMipCount = usableMips;
        UtilLogger::Warn( "IMAGE", "DDS truncated mips; using mipCount=" + std::to_string( usableMips ) + " path=" + aResolvedPath );
    }

    aOut.myWidth    = parsed.myWidth;
    aOut.myHeight   = parsed.myHeight;
    aOut.myMipCount = parsed.myMipCount;
    aOut.myFormat   = parsed.myFormat;
    return true;
}

bool UtilDdsDecode::PeekHeader( const std::string& aResolvedPath, uint32_t& aWidthOut, uint32_t& aHeightOut, Util_BcFormat& aFormatOut, bool aPreferSrgb ) {
    aWidthOut = aHeightOut = 0;
    std::ifstream file( aResolvedPath, std::ios::binary );
    if ( !file ) {
        return false;
    }
    ParsedHeader parsed{};
    std::string  error;
    if ( !ParseHeaders( file, aPreferSrgb, parsed, error ) ) {
        return false;
    }
    aWidthOut  = parsed.myWidth;
    aHeightOut = parsed.myHeight;
    aFormatOut = parsed.myFormat;
    return true;
}

const char* UtilDdsDecode::FormatName( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Unorm:
        return "BC1_UNORM";
    case Util_BcFormat::Bc1Srgb:
        return "BC1_SRGB";
    case Util_BcFormat::Bc2Unorm:
        return "BC2_UNORM";
    case Util_BcFormat::Bc2Srgb:
        return "BC2_SRGB";
    case Util_BcFormat::Bc3Unorm:
        return "BC3_UNORM";
    case Util_BcFormat::Bc3Srgb:
        return "BC3_SRGB";
    case Util_BcFormat::Bc4Unorm:
        return "BC4_UNORM";
    case Util_BcFormat::Bc4Snorm:
        return "BC4_SNORM";
    case Util_BcFormat::Bc5Unorm:
        return "BC5_UNORM";
    case Util_BcFormat::Bc5Snorm:
        return "BC5_SNORM";
    case Util_BcFormat::Bc6HUf16:
        return "BC6H_UF16";
    case Util_BcFormat::Bc6HSf16:
        return "BC6H_SF16";
    case Util_BcFormat::Bc7Unorm:
        return "BC7_UNORM";
    case Util_BcFormat::Bc7Srgb:
        return "BC7_SRGB";
    }
    return "BC_UNKNOWN";
}
