// Module: Vk_TextureLoader — decode via UtilImageDecode / UtilDdsDecode and upload to Vulkan images.
#include "Vk_TextureLoader.h"

#include "../Util/Util_DdsDecode.h"
#include "../Util/Util_EngineConfig.h"
#include "../Util/Util_ImageDecode.h"
#include "../Util/Util_Loader.h"
#include "../Util/Util_Logger.h"
#include "Vk_ResourceContext.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr std::array< const char*, 6 > kCubemapFaceNames = { "posx.png", "negx.png", "posy.png", "negy.png", "posz.png", "negz.png" };

bool EndsWithIgnoreCase( const std::string& aValue, const char* aSuffix ) {
    const size_t suffixLen = std::strlen( aSuffix );
    if ( aValue.size() < suffixLen ) {
        return false;
    }
    for ( size_t i = 0; i < suffixLen; ++i ) {
        const char a = static_cast< char >( std::tolower( static_cast< unsigned char >( aValue[ aValue.size() - suffixLen + i ] ) ) );
        const char b = static_cast< char >( std::tolower( static_cast< unsigned char >( aSuffix[ i ] ) ) );
        if ( a != b ) {
            return false;
        }
    }
    return true;
}

VkFormat ToVkFormat( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Unorm:
        return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case Util_BcFormat::Bc1Srgb:
        return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
    case Util_BcFormat::Bc2Unorm:
        return VK_FORMAT_BC2_UNORM_BLOCK;
    case Util_BcFormat::Bc2Srgb:
        return VK_FORMAT_BC2_SRGB_BLOCK;
    case Util_BcFormat::Bc3Unorm:
        return VK_FORMAT_BC3_UNORM_BLOCK;
    case Util_BcFormat::Bc3Srgb:
        return VK_FORMAT_BC3_SRGB_BLOCK;
    case Util_BcFormat::Bc4Unorm:
        return VK_FORMAT_BC4_UNORM_BLOCK;
    case Util_BcFormat::Bc4Snorm:
        return VK_FORMAT_BC4_SNORM_BLOCK;
    case Util_BcFormat::Bc5Unorm:
        return VK_FORMAT_BC5_UNORM_BLOCK;
    case Util_BcFormat::Bc5Snorm:
        return VK_FORMAT_BC5_SNORM_BLOCK;
    case Util_BcFormat::Bc6HUf16:
        return VK_FORMAT_BC6H_UFLOAT_BLOCK;
    case Util_BcFormat::Bc6HSf16:
        return VK_FORMAT_BC6H_SFLOAT_BLOCK;
    case Util_BcFormat::Bc7Unorm:
        return VK_FORMAT_BC7_UNORM_BLOCK;
    case Util_BcFormat::Bc7Srgb:
        return VK_FORMAT_BC7_SRGB_BLOCK;
    }
    return VK_FORMAT_UNDEFINED;
}

std::string PrefilterMipSubdir( const std::string& aRootDir, uint32_t aMip ) {
    char mipTag[ 8 ];
    snprintf( mipTag, sizeof( mipTag ), "mip%02u", aMip );
    return aRootDir + "/" + mipTag;
}

bool Upload2DImage( const Vk_ResourceContext& aContext, VkFormat aFormat, int aWidth, int aHeight, const uint8_t* aPixels, uint32_t aMipLevels,
                    Vk_TextureResource& aTextureOut ) {
    const VkDeviceSize imageSize = static_cast< VkDeviceSize >( aWidth ) * static_cast< VkDeviceSize >( aHeight ) * 4;
    Vk_StagingSlice    staging   = aContext.StageBytes( aPixels, imageSize );

    const VkExtent3D texExtent = { static_cast< uint32_t >( aWidth ), static_cast< uint32_t >( aHeight ), 1 };
    aContext.CreateImage( texExtent, aFormat, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                          VMA_MEMORY_USAGE_GPU_ONLY, aMipLevels, VK_SAMPLE_COUNT_1_BIT, aTextureOut.AllocImage() );
    aContext.TransitionImageLayout( aTextureOut.Image(), aFormat, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aMipLevels );
    const uint64_t completion = aContext.CopyBufferToImage( staging.myBuffer, aTextureOut.Image(), static_cast< uint32_t >( aWidth ), static_cast< uint32_t >( aHeight ),
                                                            staging.myReservation.myOffset );
    aContext.RetireStagingSlice( staging, completion );

    if ( aMipLevels > 1 ) {
        aContext.GenerateMipmaps( aTextureOut.Image(), aFormat, aWidth, aHeight, aMipLevels );
    }
    else {
        aContext.TransitionImageLayout( aTextureOut.Image(), aFormat, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, aMipLevels );
    }

    aTextureOut.ImageView() = aContext.CreateImageView( aTextureOut.Image(), aFormat, VK_IMAGE_ASPECT_COLOR_BIT, aMipLevels );
    return true;
}

bool UploadBcImage( const Vk_ResourceContext& aContext, const Util_DecodedBcImage& aImage, Vk_TextureResource& aTextureOut ) {
    const VkFormat vkFormat = ToVkFormat( aImage.myFormat );
    if ( vkFormat == VK_FORMAT_UNDEFINED ) {
        throw std::runtime_error( "UploadBcImage: unsupported BC format" );
    }

    std::vector< size_t > mipOffsets( aImage.myMipCount );
    size_t                running = 0;
    for ( uint32_t mip = 0; mip < aImage.myMipCount; ++mip ) {
        mipOffsets[ mip ] = running;
        running += UtilDdsDecode::MipByteSize( UtilDdsDecode::MipWidth( aImage.myWidth, mip ), UtilDdsDecode::MipHeight( aImage.myHeight, mip ), aImage.myFormat );
    }
    if ( running != aImage.myData.size() ) {
        throw std::runtime_error( "UploadBcImage: mip payload size mismatch" );
    }

    Vk_StagingSlice staging = aContext.StageBytes( aImage.myData.data(), static_cast< VkDeviceSize >( aImage.myData.size() ) );

    const VkExtent3D texExtent = { aImage.myWidth, aImage.myHeight, 1 };
    // BC images are not blit-filtered; only TRANSFER_DST + SAMPLED (no runtime mipgen).
    aContext.CreateImage( texExtent, vkFormat, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VMA_MEMORY_USAGE_GPU_ONLY,
                          aImage.myMipCount, VK_SAMPLE_COUNT_1_BIT, aTextureOut.AllocImage() );
    aContext.TransitionImageLayout( aTextureOut.Image(), vkFormat, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aImage.myMipCount );
    const uint64_t completion = aContext.CopyBufferToImageMips( staging.myBuffer, aTextureOut.Image(), aImage.myWidth, aImage.myHeight, aImage.myMipCount, mipOffsets.data(),
                                                                staging.myReservation.myOffset );
    aContext.RetireStagingSlice( staging, completion );
    aContext.TransitionImageLayout( aTextureOut.Image(), vkFormat, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, aImage.myMipCount );

    aTextureOut.ImageView() = aContext.CreateImageView( aTextureOut.Image(), vkFormat, VK_IMAGE_ASPECT_COLOR_BIT, aImage.myMipCount );
    return true;
}

}  // namespace

Vk_TextureCpuData Vk_TextureLoader::DecodeTexture( const Util_EngineConfig& aConfig, const std::string& aFilename, int aSrgb ) {
    const std::string resolvedPath = UtilLoader::ResolvePath( aConfig, aFilename );
    UtilLogger::Info( "STREAM", "Worker decoding texture: " + resolvedPath );

    Vk_TextureCpuData result{};

    if ( EndsWithIgnoreCase( resolvedPath, ".dds" ) ) {
        const bool preferSrgb = aSrgb < 0 ? !UtilDdsDecode::PathSuggestsLinear( resolvedPath ) : aSrgb != 0;
        if ( !UtilDdsDecode::LoadBcFromFile( resolvedPath, result.myBc, preferSrgb ) ) {
            throw std::runtime_error( "failed to load DDS texture image!" );
        }
        if ( aSrgb >= 0 ) {
            switch ( result.myBc.myFormat ) {
            case Util_BcFormat::Bc1Unorm:
            case Util_BcFormat::Bc1Srgb:
                result.myBc.myFormat = aSrgb ? Util_BcFormat::Bc1Srgb : Util_BcFormat::Bc1Unorm;
                break;
            case Util_BcFormat::Bc2Unorm:
            case Util_BcFormat::Bc2Srgb:
                result.myBc.myFormat = aSrgb ? Util_BcFormat::Bc2Srgb : Util_BcFormat::Bc2Unorm;
                break;
            case Util_BcFormat::Bc3Unorm:
            case Util_BcFormat::Bc3Srgb:
                result.myBc.myFormat = aSrgb ? Util_BcFormat::Bc3Srgb : Util_BcFormat::Bc3Unorm;
                break;
            case Util_BcFormat::Bc7Unorm:
            case Util_BcFormat::Bc7Srgb:
                result.myBc.myFormat = aSrgb ? Util_BcFormat::Bc7Srgb : Util_BcFormat::Bc7Unorm;
                break;
            default:
                break;
            }
        }
        result.myBlockCompressed = true;
        result.myFormat          = ToVkFormat( result.myBc.myFormat );
        result.myMipLevels       = result.myBc.myMipCount;
        UtilLogger::Info( "STREAM", std::string( "Decoded DDS format=" ) + UtilDdsDecode::FormatName( result.myBc.myFormat ) + " size=" + std::to_string( result.myBc.myWidth )
                                        + "x" + std::to_string( result.myBc.myHeight ) + " mips=" + std::to_string( result.myBc.myMipCount ) );
        return result;
    }

    if ( !UtilImageDecode::LoadRgba8FromFile( resolvedPath, result.myRgba8 ) ) {
        throw std::runtime_error( "failed to load texture image!" );
    }

    const bool useRuntimeMipmap = aConfig.GetFeatures().myRuntimeMipmap;
    result.myMipLevels          = useRuntimeMipmap ? static_cast< uint32_t >( std::floor( std::log2( std::max( result.myRgba8.myWidth, result.myRgba8.myHeight ) ) ) ) + 1 : 1;
    result.myFormat             = aSrgb == 0 ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R8G8B8A8_SRGB;
    return result;
}

bool Vk_TextureLoader::UploadTexture( const Vk_TextureCpuData& aDecoded, const Vk_ResourceContext& aContext, Vk_TextureResource& aTextureOut ) {
    if ( aDecoded.myBlockCompressed ) {
        return UploadBcImage( aContext, aDecoded.myBc, aTextureOut );
    }
    if ( !aDecoded.myRgba8.IsValid() ) {
        throw std::runtime_error( "UploadTexture: invalid RGBA8 CPU package" );
    }
    return Upload2DImage( aContext, aDecoded.myFormat, aDecoded.myRgba8.myWidth, aDecoded.myRgba8.myHeight, aDecoded.myRgba8.myPixels.data(), aDecoded.myMipLevels,
                          aTextureOut );
}

Vk_TextureCpuData Vk_TextureLoader::MakeFallbackTexture() {
    Vk_TextureCpuData fallback{};
    fallback.myFormat         = VK_FORMAT_R8G8B8A8_UNORM;
    fallback.myMipLevels      = 1;
    fallback.myRgba8.myWidth  = 1;
    fallback.myRgba8.myHeight = 1;
    fallback.myRgba8.myPixels = { 255, 0, 255, 255 };
    return fallback;
}

bool Vk_TextureLoader::LoadImage2D( const Util_EngineConfig& aConfig, const std::string& aFilename, const Vk_ResourceContext& aContext, VkFormat aFormat,
                                    Vk_TextureResource& aTextureOut ) {
    const std::string      resolvedPath = UtilLoader::ResolvePath( aConfig, aFilename );
    Util_DecodedRgba8Image decoded{};
    UtilLogger::Info( "RESOURCE", "Loading 2D image: " + resolvedPath );
    if ( !UtilImageDecode::LoadRgba8FromFile( resolvedPath, decoded ) ) {
        throw std::runtime_error( "failed to load image" );
    }

    return Upload2DImage( aContext, aFormat, decoded.myWidth, decoded.myHeight, decoded.myPixels.data(), 1, aTextureOut );
}

bool Vk_TextureLoader::LoadCubemapFromFaceDirectory( const Util_EngineConfig& aConfig, const std::string& aDirectory, const Vk_ResourceContext& aContext, VkFormat aFormat,
                                                     Vk_TextureResource& aTextureOut, uint32_t aMipLevels ) {
    int faceWidth  = 0;
    int faceHeight = 0;

    std::vector< std::vector< uint8_t > > facePixels;
    facePixels.reserve( kCubemapFaceNames.size() );

    for ( const char* faceName : kCubemapFaceNames ) {
        const std::string      resolvedPath = UtilLoader::ResolvePath( aConfig, aDirectory + "/" + faceName );
        Util_DecodedRgba8Image decoded{};
        if ( !UtilImageDecode::LoadRgba8FromFile( resolvedPath, decoded ) ) {
            throw std::runtime_error( "failed to load cubemap face" );
        }
        if ( faceWidth == 0 ) {
            faceWidth  = decoded.myWidth;
            faceHeight = decoded.myHeight;
        }
        else if ( decoded.myWidth != faceWidth || decoded.myHeight != faceHeight ) {
            throw std::runtime_error( "cubemap face size mismatch: " + resolvedPath );
        }

        facePixels.push_back( std::move( decoded.myPixels ) );
    }

    const VkDeviceSize      faceBytes    = static_cast< VkDeviceSize >( faceWidth ) * static_cast< VkDeviceSize >( faceHeight ) * 4;
    const VkImageUsageFlags cubemapUsage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    aContext.CreateCubemapImage( { static_cast< uint32_t >( faceWidth ), static_cast< uint32_t >( faceHeight ) }, aFormat, cubemapUsage, VMA_MEMORY_USAGE_GPU_ONLY, aMipLevels,
                                 aTextureOut.AllocImage() );
    aContext.TransitionCubemapLayout( aTextureOut.Image(), aFormat, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aMipLevels );

    for ( uint32_t faceIndex = 0; faceIndex < static_cast< uint32_t >( facePixels.size() ); ++faceIndex ) {
        Vk_StagingSlice staging    = aContext.StageBytes( facePixels[ faceIndex ].data(), faceBytes );
        const uint64_t  completion = aContext.CopyBufferToCubemapFace( staging.myBuffer, aTextureOut.Image(), static_cast< uint32_t >( faceWidth ),
                                                                       static_cast< uint32_t >( faceHeight ), faceIndex, 0, staging.myReservation.myOffset );
        aContext.RetireStagingSlice( staging, completion );
    }

    if ( aMipLevels > 1 ) {
        aContext.GenerateCubemapMipmaps( aTextureOut.Image(), aFormat, faceWidth, faceHeight, aMipLevels );
    }
    else {
        aContext.TransitionCubemapLayout( aTextureOut.Image(), aFormat, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, aMipLevels );
    }

    aTextureOut.ImageView() = aContext.CreateCubemapImageView( aTextureOut.Image(), aFormat, VK_IMAGE_ASPECT_COLOR_BIT, aMipLevels );
    UtilLogger::Info( "RESOURCE", "Loaded cubemap faces from " + aDirectory + " size=" + std::to_string( faceWidth ) );
    return true;
}

bool Vk_TextureLoader::LoadCubemapMipChainFromFaceDirectories( const Util_EngineConfig& aConfig, const std::string& aRootDir, const Vk_ResourceContext& aContext,
                                                               VkFormat aFormat, Vk_TextureResource& aTextureOut, uint32_t aMipCount ) {
    if ( aMipCount == 0u ) {
        throw std::runtime_error( "LoadCubemapMipChainFromFaceDirectories: mipCount must be >= 1" );
    }

    int baseFaceWidth  = 0;
    int baseFaceHeight = 0;
    for ( const char* faceName : kCubemapFaceNames ) {
        const std::string      resolvedPath = UtilLoader::ResolvePath( aConfig, PrefilterMipSubdir( aRootDir, 0 ) + "/" + faceName );
        Util_DecodedRgba8Image decoded{};
        if ( !UtilImageDecode::LoadRgba8FromFile( resolvedPath, decoded ) ) {
            throw std::runtime_error( "failed to load prefilter mip chain mip00" );
        }
        if ( baseFaceWidth == 0 ) {
            baseFaceWidth  = decoded.myWidth;
            baseFaceHeight = decoded.myHeight;
        }
        else if ( decoded.myWidth != baseFaceWidth || decoded.myHeight != baseFaceHeight ) {
            throw std::runtime_error( "prefilter mip0 face size mismatch: " + resolvedPath );
        }
    }

    const VkImageUsageFlags cubemapUsage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    aContext.CreateCubemapImage( { static_cast< uint32_t >( baseFaceWidth ), static_cast< uint32_t >( baseFaceHeight ) }, aFormat, cubemapUsage, VMA_MEMORY_USAGE_GPU_ONLY,
                                 aMipCount, aTextureOut.AllocImage() );
    aContext.TransitionCubemapLayout( aTextureOut.Image(), aFormat, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aMipCount );

    for ( uint32_t mip = 0; mip < aMipCount; ++mip ) {
        const uint32_t    faceWidth  = std::max( 1u, static_cast< uint32_t >( baseFaceWidth ) >> mip );
        const uint32_t    faceHeight = std::max( 1u, static_cast< uint32_t >( baseFaceHeight ) >> mip );
        const std::string mipDir     = PrefilterMipSubdir( aRootDir, mip );

        for ( uint32_t faceIndex = 0; faceIndex < static_cast< uint32_t >( kCubemapFaceNames.size() ); ++faceIndex ) {
            const std::string      resolvedPath = UtilLoader::ResolvePath( aConfig, mipDir + "/" + kCubemapFaceNames[ faceIndex ] );
            Util_DecodedRgba8Image decoded{};
            if ( !UtilImageDecode::LoadRgba8FromFile( resolvedPath, decoded ) ) {
                throw std::runtime_error( "failed to load prefilter mip chain face" );
            }
            if ( static_cast< uint32_t >( decoded.myWidth ) != faceWidth || static_cast< uint32_t >( decoded.myHeight ) != faceHeight ) {
                throw std::runtime_error( "prefilter mip face size mismatch: " + resolvedPath );
            }

            const VkDeviceSize faceBytes = static_cast< VkDeviceSize >( faceWidth ) * static_cast< VkDeviceSize >( faceHeight ) * 4;
            Vk_StagingSlice    staging   = aContext.StageBytes( decoded.myPixels.data(), faceBytes );
            const uint64_t     completion =
                aContext.CopyBufferToCubemapFace( staging.myBuffer, aTextureOut.Image(), faceWidth, faceHeight, faceIndex, mip, staging.myReservation.myOffset );
            aContext.RetireStagingSlice( staging, completion );
        }
    }

    aContext.TransitionCubemapLayout( aTextureOut.Image(), aFormat, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, aMipCount );
    aTextureOut.ImageView() = aContext.CreateCubemapImageView( aTextureOut.Image(), aFormat, VK_IMAGE_ASPECT_COLOR_BIT, aMipCount );
    UtilLogger::Info( "RESOURCE",
                      "Loaded offline prefilter mip chain from " + aRootDir + " mips=" + std::to_string( aMipCount ) + " base=" + std::to_string( baseFaceWidth ) );
    return true;
}
