#pragma once

#include "../Util/Util_DdsDecode.h"
#include "../Util/Util_ImageDecode.h"
#include "Vk_Types.h"

#include <cstddef>

struct Vk_ResourceContext;
struct Util_EngineConfig;

// CPU-side texture package. It is safe to create on a worker because it owns
// only decoded bytes and metadata—never Vulkan handles.
struct Vk_TextureCpuData {
    bool                   myBlockCompressed = false;
    VkFormat               myFormat          = VK_FORMAT_UNDEFINED;
    uint32_t               myMipLevels       = 1;
    Util_DecodedRgba8Image myRgba8{};
    Util_DecodedBcImage    myBc{};

    size_t ByteSize() const {
        return myBlockCompressed ? myBc.myData.size() : myRgba8.myPixels.size();
    }
};

// GPU texture / cubemap upload (RGBA8 via stb, or BC DDS). Path resolve via UtilLoader; no Util↔Vulkan cycle on Util headers.
namespace Vk_TextureLoader {

// Worker stage: file I/O + decode only.
Vk_TextureCpuData DecodeTexture( const Util_EngineConfig& aConfig, const std::string& aFilename, int aSrgb = -1 );

// Render-thread stage: consumes decoded bytes and creates the GPU image.
bool UploadTexture( const Vk_TextureCpuData& aDecoded, const Vk_ResourceContext& aContext, Vk_TextureResource& aTextureOut );

// Visible fallback used when an asset fails to decode (1x1 magenta).
Vk_TextureCpuData MakeFallbackTexture();

// Cubemap faces: posx, negx, posy, negy, posz, negz PNGs in aDirectory (logical path).
bool LoadCubemapFromFaceDirectory( const Util_EngineConfig& aConfig, const std::string& aDirectory, const Vk_ResourceContext& aContext, VkFormat aFormat,
                                   Vk_TextureResource& aTextureOut, uint32_t aMipLevels );

// Offline GGX prefilter mips: aRootDir/mip00..mipNN/{face}.png (no GPU box-filter mips).
bool LoadCubemapMipChainFromFaceDirectories( const Util_EngineConfig& aConfig, const std::string& aRootDir, const Vk_ResourceContext& aContext, VkFormat aFormat,
                                             Vk_TextureResource& aTextureOut, uint32_t aMipCount );

// 2D image without sRGB (BRDF LUT).
bool LoadImage2D( const Util_EngineConfig& aConfig, const std::string& aFilename, const Vk_ResourceContext& aContext, VkFormat aFormat, Vk_TextureResource& aTextureOut );

}  // namespace Vk_TextureLoader
