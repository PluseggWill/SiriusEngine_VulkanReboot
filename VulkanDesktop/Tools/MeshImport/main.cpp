// Module: MeshImport — offline OBJ/glTF → `.smesh` blob + optional scene fragment (S10 / G3).
// Build: Tools/MeshImport/BuildMeshImport.bat → bin/MeshImport.exe
//
// Usage:
//   MeshImport --input <file.obj|.gltf|.glb> --out-dir <dir> [--mesh-id <id>] [--tex-max <px>]
//   MeshImport --batch-obj-dir <dir> --out-dir <dir>
//   MeshImport --verify <file.smesh>

#define CGLTF_IMPLEMENTATION
#include <cgltf/cgltf.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb-master/stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb-master/stb_image_write.h>
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb-master/stb_image_resize.h>

#include "../../Gfx/Scene/Gfx_MeshBlob.h"
#include "../../Gfx/Scene/Gfx_MeshCpu.h"
#include "../../Util/Util_DdsDecode.h"
#include "../../Util/Util_ObjLoad.h"

#include <nlohmann/json.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using json   = nlohmann::json;

namespace {

void PrintUsage() {
    std::cerr << "MeshImport — OBJ/glTF → .smesh (S10)\n"
              << "  --input <path>           OBJ / glTF / GLB\n"
              << "  --out-dir <dir>          Output directory for blobs (+ textures for glTF)\n"
              << "  --mesh-id <id>           Blob stem for single OBJ (default: input stem)\n"
              << "  --batch-obj-dir <dir>    Import every *.obj in directory\n"
              << "  --tex-max <px>           Max texture edge (default 1024; 0 = no downscale)\n"
              << "  --texconv <exe>          DirectXTex texconv path (else TEXCONV env or .tools/DirectXTex/texconv.exe)\n"
              << "  --scene-out <json>       Write scene fragment (meshes/textures/materials/entities)\n"
              << "  --orca-bistro           Apply documented ORCA PBR channels and DirectX normals\n"
              << "  --batch-cell <meters>   Merge compatible static identity-transform scene meshes by spatial cell\n"
              << "  --verify <file.smesh>    Verify blob + sidecar meta\n"
              << "  --axis-y-up-to-z-up     Apply Rx(+90°) to imported geometry (glTF Y-up → engine Z-up)\n";
}

std::string ToLowerExt( const fs::path& aPath ) {
    std::string e = aPath.extension().string();
    for ( char& c : e ) {
        if ( c >= 'A' && c <= 'Z' ) {
            c = static_cast< char >( c - 'A' + 'a' );
        }
    }
    return e;
}

std::string SafeId( std::string aName ) {
    for ( char& c : aName ) {
        if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) ) ) {
            c = '_';
        }
        if ( c >= 'A' && c <= 'Z' ) {
            c = static_cast< char >( c - 'A' + 'a' );
        }
    }
    while ( !aName.empty() && aName.front() == '_' ) {
        aName.erase( aName.begin() );
    }
    while ( !aName.empty() && aName.back() == '_' ) {
        aName.pop_back();
    }
    return aName.empty() ? "mesh" : aName;
}

std::string QuoteArg( const fs::path& aPath ) {
    const std::string s = aPath.string();
    // Avoid quoting when unnecessary: MSVC std::system -> cmd /C breaks on leading quotes
    // ("The filename, directory name, or volume label syntax is incorrect.").
    if ( s.find_first_of( " \t\"&<>|^" ) == std::string::npos ) {
        return s;
    }
    return "\"" + s + "\"";
}

const char* TexconvFormatFlag( Util_BcFormat aFormat ) {
    switch ( aFormat ) {
    case Util_BcFormat::Bc1Unorm:
        return "BC1_UNORM";
    case Util_BcFormat::Bc1Srgb:
        return "BC1_UNORM_SRGB";
    case Util_BcFormat::Bc2Unorm:
        return "BC2_UNORM";
    case Util_BcFormat::Bc2Srgb:
        return "BC2_UNORM_SRGB";
    case Util_BcFormat::Bc3Unorm:
        return "BC3_UNORM";
    case Util_BcFormat::Bc3Srgb:
        return "BC3_UNORM_SRGB";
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
        return "BC7_UNORM_SRGB";
    }
    return "BC1_UNORM";
}

fs::path ResolveTexconv( const fs::path& aCliOverride ) {
    if ( !aCliOverride.empty() && fs::exists( aCliOverride ) ) {
        return aCliOverride;
    }
    if ( const char* env = std::getenv( "TEXCONV" ) ) {
        const fs::path fromEnv( env );
        if ( fs::exists( fromEnv ) ) {
            return fromEnv;
        }
    }
    fs::path cursor = fs::current_path();
    for ( int i = 0; i < 10; ++i ) {
        const fs::path candidate = cursor / ".tools" / "DirectXTex" / "texconv.exe";
        if ( fs::exists( candidate ) ) {
            return candidate;
        }
        if ( !cursor.has_parent_path() || cursor == cursor.root_path() ) {
            break;
        }
        cursor = cursor.parent_path();
    }
    return {};
}

std::string CopyOrResizeDds( const fs::path& aSrc, const fs::path& aDstDir, const std::string& aStem, int aTexMax, const fs::path& aTexconvOverride, int aSrgb = -1 ) {
    fs::create_directories( aDstDir );
    const fs::path dst = aDstDir / ( aStem + ".dds" );

    uint32_t      width      = 0;
    uint32_t      height     = 0;
    Util_BcFormat format     = Util_BcFormat::Bc1Unorm;
    const bool    preferSrgb = aSrgb < 0 ? !UtilDdsDecode::PathSuggestsLinear( aSrc.string() ) : aSrgb != 0;
    if ( !UtilDdsDecode::PeekHeader( aSrc.string(), width, height, format, preferSrgb ) ) {
        throw std::runtime_error( "failed to parse DDS header: " + aSrc.string() );
    }

    if ( aSrgb >= 0 ) {
        switch ( format ) {
        case Util_BcFormat::Bc1Unorm:
        case Util_BcFormat::Bc1Srgb:
            format = aSrgb ? Util_BcFormat::Bc1Srgb : Util_BcFormat::Bc1Unorm;
            break;
        case Util_BcFormat::Bc2Unorm:
        case Util_BcFormat::Bc2Srgb:
            format = aSrgb ? Util_BcFormat::Bc2Srgb : Util_BcFormat::Bc2Unorm;
            break;
        case Util_BcFormat::Bc3Unorm:
        case Util_BcFormat::Bc3Srgb:
            format = aSrgb ? Util_BcFormat::Bc3Srgb : Util_BcFormat::Bc3Unorm;
            break;
        case Util_BcFormat::Bc7Unorm:
        case Util_BcFormat::Bc7Srgb:
            format = aSrgb ? Util_BcFormat::Bc7Srgb : Util_BcFormat::Bc7Unorm;
            break;
        default:
            break;
        }
    }
    const bool needsResize = aTexMax > 0 && ( static_cast< int >( width ) > aTexMax || static_cast< int >( height ) > aTexMax );
    if ( !needsResize ) {
        fs::copy_file( aSrc, dst, fs::copy_options::overwrite_existing );
        return dst.generic_string();
    }

    const fs::path texconv = ResolveTexconv( aTexconvOverride );
    if ( texconv.empty() ) {
        throw std::runtime_error( "DDS --tex-max resize requires texconv.exe (set --texconv, TEXCONV, or install .tools/DirectXTex/texconv.exe)" );
    }

    int         outW  = static_cast< int >( width );
    int         outH  = static_cast< int >( height );
    const float scale = static_cast< float >( aTexMax ) / static_cast< float >( std::max( width, height ) );
    outW              = std::max( 1, static_cast< int >( std::lround( static_cast< float >( width ) * scale ) ) );
    outH              = std::max( 1, static_cast< int >( std::lround( static_cast< float >( height ) * scale ) ) );

    const fs::path scratchDir = aDstDir / ".texconv_tmp";
    fs::create_directories( scratchDir );
    const fs::path scratchOut = scratchDir / ( aSrc.stem().string() + ".dds" );

    // Build argv-style command. On Win32, if any arg is quoted, wrap the whole line in an extra
    // pair of quotes so cmd /C (via std::system) does not mis-parse the executable path.
    std::string inner = QuoteArg( texconv ) + " -nologo -y -ft dds -f " + TexconvFormatFlag( format ) + " -w " + std::to_string( outW ) + " -h " + std::to_string( outH )
                        + ( preferSrgb ? " -srgb" : " --ignore-srgb" ) + " -m 0 -o " + QuoteArg( scratchDir ) + " -- " + QuoteArg( aSrc );
#if defined( _WIN32 )
    const bool        needsWrap = inner.find( '"' ) != std::string::npos;
    const std::string cmd       = needsWrap ? ( "\"" + inner + "\"" ) : inner;
#else
    const std::string cmd = inner;
#endif
    std::cout << "[MeshImport] texconv resize " << aSrc.filename().string() << " -> " << outW << "x" << outH << "\n";
    const int rc = std::system( cmd.c_str() );
    if ( rc != 0 || !fs::exists( scratchOut ) ) {
        throw std::runtime_error( "texconv failed for " + aSrc.string() + " (exit=" + std::to_string( rc ) + ")" );
    }
    fs::copy_file( scratchOut, dst, fs::copy_options::overwrite_existing );
    std::error_code ec;
    fs::remove_all( scratchDir, ec );
    return dst.generic_string();
}

std::string CopyOrResizeTexture( const fs::path& aSrc, const fs::path& aDstDir, const std::string& aStem, int aTexMax, const fs::path& aTexconvOverride, int aSrgb = -1 ) {
    fs::create_directories( aDstDir );
    if ( ToLowerExt( aSrc ) == ".dds" ) {
        return CopyOrResizeDds( aSrc, aDstDir, aStem, aTexMax, aTexconvOverride, aSrgb );
    }

    int      w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load( aSrc.string().c_str(), &w, &h, &comp, 4 );
    if ( pixels == nullptr ) {
        // Fallback: copy original bytes
        const fs::path dst = aDstDir / ( aStem + aSrc.extension().string() );
        fs::copy_file( aSrc, dst, fs::copy_options::overwrite_existing );
        return dst.generic_string();
    }

    int outW = w;
    int outH = h;
    if ( aTexMax > 0 && ( w > aTexMax || h > aTexMax ) ) {
        const float scale = static_cast< float >( aTexMax ) / static_cast< float >( std::max( w, h ) );
        outW              = std::max( 1, static_cast< int >( std::lround( w * scale ) ) );
        outH              = std::max( 1, static_cast< int >( std::lround( h * scale ) ) );
    }

    std::vector< stbi_uc > outPixels( static_cast< size_t >( outW ) * static_cast< size_t >( outH ) * 4u );
    if ( outW != w || outH != h ) {
        if ( aSrgb == 1 )
            stbir_resize_uint8_srgb( pixels, w, h, 0, outPixels.data(), outW, outH, 0, 4, 3, 0 );
        else
            stbir_resize_uint8( pixels, w, h, 0, outPixels.data(), outW, outH, 0, 4 );
    }
    else {
        std::memcpy( outPixels.data(), pixels, outPixels.size() );
    }
    stbi_image_free( pixels );

    const fs::path dst = aDstDir / ( aStem + ".png" );
    if ( !stbi_write_png( dst.string().c_str(), outW, outH, 4, outPixels.data(), outW * 4 ) ) {
        throw std::runtime_error( "failed to write texture " + dst.string() );
    }
    return dst.generic_string();
}

void ApplyYUpToZUp( Gfx_MeshCpu& aMesh ) {
    // Engine Z-up: R_x(+90°) — (x,y,z)_yup → (x,-z,y)_zup.
    // Use for glTF/FBX sources that are Y-up (Bistro). Sponza OBJ path applies the same via entity matrix.
    for ( Gfx_Vertex& v : aMesh.myVertices ) {
        const float y  = v.pos.y;
        const float z  = v.pos.z;
        v.pos.y        = -z;
        v.pos.z        = y;
        const float ny = v.normal.y;
        const float nz = v.normal.z;
        v.normal.y     = -nz;
        v.normal.z     = ny;
    }
    if ( !aMesh.myVertices.empty() ) {
        glm::vec3 mn = aMesh.myVertices.front().pos;
        glm::vec3 mx = mn;
        for ( const Gfx_Vertex& v : aMesh.myVertices ) {
            mn = glm::min( mn, v.pos );
            mx = glm::max( mx, v.pos );
        }
        aMesh.myLocalBounds.myMin = mn;
        aMesh.myLocalBounds.myMax = mx;
    }
}

int ImportObjFile( const fs::path& aInput, const fs::path& aOutDir, const std::string& aMeshId, bool aAxisRemap, json* aSceneOut ) {
    fs::create_directories( aOutDir );
    Gfx_MeshCpu mesh;
    mesh.LoadFromPath( aInput.string() );
    if ( aAxisRemap ) {
        ApplyYUpToZUp( mesh );
    }
    const fs::path outBlob = aOutDir / ( aMeshId + ".smesh" );
    Gfx_MeshBlobSave( outBlob.string(), mesh );
    std::cout << "[MeshImport] OBJ " << aInput.filename().string() << " -> " << outBlob.string() << " verts=" << mesh.myVertices.size() << " idx=" << mesh.myIndices.size()
              << "\n";

    if ( aSceneOut != nullptr ) {
        ( *aSceneOut )[ "meshes" ].push_back( json{ { "id", aMeshId }, { "path", outBlob.generic_string() } } );
    }
    return 0;
}

cgltf_result LoadGltf( const fs::path& aPath, cgltf_data** aOut ) {
    cgltf_options options{};
    cgltf_data*   data = nullptr;
    cgltf_result  r    = cgltf_parse_file( &options, aPath.string().c_str(), &data );
    if ( r != cgltf_result_success ) {
        return r;
    }
    r = cgltf_load_buffers( &options, data, aPath.string().c_str() );
    if ( r != cgltf_result_success ) {
        cgltf_free( data );
        return r;
    }
    *aOut = data;
    return cgltf_result_success;
}

glm::mat4 NodeWorld( const cgltf_node* aNode ) {
    cgltf_float m[ 16 ];
    cgltf_node_transform_world( aNode, m );
    return glm::mat4( m[ 0 ], m[ 1 ], m[ 2 ], m[ 3 ], m[ 4 ], m[ 5 ], m[ 6 ], m[ 7 ], m[ 8 ], m[ 9 ], m[ 10 ], m[ 11 ], m[ 12 ], m[ 13 ], m[ 14 ], m[ 15 ] );
}

bool ReadAccessorVec3( const cgltf_accessor* aAcc, size_t aIndex, glm::vec3& aOut ) {
    float v[ 3 ] = { 0, 0, 0 };
    if ( !cgltf_accessor_read_float( aAcc, aIndex, v, 3 ) ) {
        return false;
    }
    aOut = { v[ 0 ], v[ 1 ], v[ 2 ] };
    return true;
}

bool ReadAccessorVec2( const cgltf_accessor* aAcc, size_t aIndex, glm::vec2& aOut ) {
    float v[ 2 ] = { 0, 0 };
    if ( !cgltf_accessor_read_float( aAcc, aIndex, v, 2 ) ) {
        return false;
    }
    aOut = { v[ 0 ], v[ 1 ] };
    return true;
}

std::string WriteResizedRgba( const stbi_uc* aPixels, int aW, int aH, const fs::path& aDstDir, const std::string& aStem, int aTexMax ) {
    fs::create_directories( aDstDir );
    int outW = aW;
    int outH = aH;
    if ( aTexMax > 0 && ( aW > aTexMax || aH > aTexMax ) ) {
        const float scale = static_cast< float >( aTexMax ) / static_cast< float >( std::max( aW, aH ) );
        outW              = std::max( 1, static_cast< int >( std::lround( aW * scale ) ) );
        outH              = std::max( 1, static_cast< int >( std::lround( aH * scale ) ) );
    }
    std::vector< stbi_uc > outPixels( static_cast< size_t >( outW ) * static_cast< size_t >( outH ) * 4u );
    if ( outW != aW || outH != aH ) {
        stbir_resize_uint8( aPixels, aW, aH, 0, outPixels.data(), outW, outH, 0, 4 );
    }
    else {
        std::memcpy( outPixels.data(), aPixels, outPixels.size() );
    }
    const fs::path dst = aDstDir / ( aStem + ".png" );
    if ( !stbi_write_png( dst.string().c_str(), outW, outH, 4, outPixels.data(), outW * 4 ) ) {
        throw std::runtime_error( "failed to write texture " + dst.string() );
    }
    return dst.generic_string();
}

std::string ExportGltfTexture( const cgltf_texture* aTex, const fs::path& aGltfPath, const fs::path& aDstDir, const std::string& aStem, int aTexMax,
                               const fs::path& aTexconvOverride, bool aSrgb ) {
    if ( aTex == nullptr || aTex->image == nullptr ) {
        return {};
    }
    const cgltf_image* image = aTex->image;
    if ( image->uri != nullptr ) {
        const fs::path src = aGltfPath.parent_path() / image->uri;
        return CopyOrResizeTexture( src, aDstDir, aStem, aTexMax, aTexconvOverride, aSrgb ? 1 : 0 );
    }
    if ( image->buffer_view != nullptr ) {
        const cgltf_buffer_view* view = image->buffer_view;
        const uint8_t*           data = static_cast< const uint8_t* >( view->buffer->data ) + view->offset;
        int                      w = 0, h = 0, comp = 0;
        stbi_uc*                 pixels = stbi_load_from_memory( data, static_cast< int >( view->size ), &w, &h, &comp, 4 );
        if ( pixels == nullptr ) {
            // Embedded DDS (or other non-stb): dump raw bytes then run DDS path if magic matches.
            if ( view->size >= 4 && std::memcmp( data, "DDS ", 4 ) == 0 ) {
                const fs::path tmp = aDstDir / ( aStem + "_embedded.dds" );
                {
                    std::ofstream out( tmp, std::ios::binary );
                    out.write( reinterpret_cast< const char* >( data ), static_cast< std::streamsize >( view->size ) );
                }
                const std::string outPath = CopyOrResizeDds( tmp, aDstDir, aStem, aTexMax, aTexconvOverride, aSrgb ? 1 : 0 );
                std::error_code   ec;
                fs::remove( tmp, ec );
                return outPath;
            }
            throw std::runtime_error( "failed to decode embedded glTF image" );
        }
        const std::string out = WriteResizedRgba( pixels, w, h, aDstDir, aStem, aTexMax );
        stbi_image_free( pixels );
        return out;
    }
    return {};
}

int ImportGltfFile( const fs::path& aInput, const fs::path& aOutDir, int aTexMax, bool aAxisRemap, bool aOrcaBistro, json* aSceneOut, const fs::path& aTexconvOverride ) {
    cgltf_data* data = nullptr;
    if ( LoadGltf( aInput, &data ) != cgltf_result_success ) {
        std::cerr << "[MeshImport] failed to parse glTF: " << aInput << "\n";
        return 1;
    }

    fs::create_directories( aOutDir );
    const fs::path texDir  = aOutDir / "textures";
    const fs::path meshDir = aOutDir / "meshes";
    fs::create_directories( texDir );
    fs::create_directories( meshDir );

    json scene;
    scene[ "meshes" ]        = json::array();
    scene[ "textures" ]      = json::array();
    scene[ "materials" ]     = json::array();
    scene[ "logicalMeshes" ] = json::array();
    scene[ "entities" ]      = json::array();

    std::unordered_map< std::string, std::string >           textureIdByPtr;
    std::unordered_map< const cgltf_material*, std::string > materialIdByPtr;
    int                                                      transparentCount = 0;
    int                                                      maskCount        = 0;

    auto ensureTexture = [ & ]( const cgltf_texture* aTex, bool aSrgb = true ) -> std::string {
        if ( aTex == nullptr ) {
            return {};
        }
        const std::string key = std::to_string( reinterpret_cast< uintptr_t >( aTex ) ) + ( aSrgb ? "_color" : "_linear" );
        const auto        it  = textureIdByPtr.find( key );
        if ( it != textureIdByPtr.end() ) {
            return it->second;
        }
        if ( aTex->image == nullptr ) {
            return {};
        }
        const std::string id =
            "tex_"
            + SafeId( aTex->image->name ? aTex->image->name
                                        : ( aTex->image->uri ? fs::path( aTex->image->uri ).stem().string() : ( "t" + std::to_string( textureIdByPtr.size() ) ) ) )
            + ( aSrgb ? "_color" : "_linear" );
        const std::string outPath = ExportGltfTexture( aTex, aInput, texDir, id, aTexMax, aTexconvOverride, aSrgb );
        if ( outPath.empty() ) {
            return {};
        }
        textureIdByPtr[ key ] = id;
        scene[ "textures" ].push_back( json{ { "id", id }, { "path", outPath }, { "srgb", aSrgb } } );
        return id;
    };

    auto ensureMaterial = [ & ]( const cgltf_material* aMat ) -> std::string {
        if ( aMat == nullptr ) {
            const std::string id = "mat_default";
            if ( materialIdByPtr.find( nullptr ) == materialIdByPtr.end() ) {
                materialIdByPtr[ nullptr ] = id;
                scene[ "materials" ].push_back( json{ { "id", id },
                                                      { "shader", "lit" },
                                                      { "texture", scene[ "textures" ].empty() ? "" : scene[ "textures" ][ 0 ][ "id" ] },
                                                      { "roughness", 0.5 },
                                                      { "metallic", 0.0 } } );
            }
            return materialIdByPtr[ nullptr ];
        }
        const auto it = materialIdByPtr.find( aMat );
        if ( it != materialIdByPtr.end() ) {
            return it->second;
        }
        const std::string id = "mat_" + SafeId( aMat->name ? aMat->name : ( "m" + std::to_string( materialIdByPtr.size() ) ) );
        std::string       texId;
        float             roughness   = 0.5f;
        float             metallic    = 0.0f;
        float             alpha       = 1.0f;
        std::string       alphaMode   = "opaque";
        bool              transparent = false;
        glm::vec4         baseColor{ 1, 1, 1, 1 };

        if ( aMat->has_pbr_metallic_roughness ) {
            const auto& pbr = aMat->pbr_metallic_roughness;
            baseColor       = { pbr.base_color_factor[ 0 ], pbr.base_color_factor[ 1 ], pbr.base_color_factor[ 2 ], pbr.base_color_factor[ 3 ] };
            roughness       = pbr.roughness_factor;
            metallic        = pbr.metallic_factor;
            texId           = ensureTexture( pbr.base_color_texture.texture );
            alpha           = 1.0f;  // baseColor.a is multiplied in the shader exactly once
        }
        if ( aMat->alpha_mode == cgltf_alpha_mode_blend ) {
            alphaMode   = "blend";
            transparent = true;
            ++transparentCount;
        }
        else if ( aMat->alpha_mode == cgltf_alpha_mode_mask ) {
            alphaMode = "mask";
            ++maskCount;
        }
        // HEURISTIC (content debt): ORCA Bistro foliage often stays glTF OPAQUE while DDS carries cutout.
        // Prefer explicit alphaMode=mask in authored JSON when available; name match is a last-resort import aid.
        else if ( aMat->name != nullptr ) {
            std::string nameLower = aMat->name;
            for ( char& c : nameLower ) {
                c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
            }
            const bool exclude = nameLower.find( "trunk" ) != std::string::npos || nameLower.find( "glass" ) != std::string::npos
                                 || nameLower.find( "metal" ) != std::string::npos || nameLower.find( "pavement" ) != std::string::npos
                                 || nameLower.find( "cobble" ) != std::string::npos || nameLower.find( "pot" ) != std::string::npos;
            const bool cutoutHint =
                !exclude
                && ( nameLower.find( "foliage" ) != std::string::npos || nameLower.find( "leaf" ) != std::string::npos || nameLower.find( "leaves" ) != std::string::npos
                     || nameLower.find( "ivy" ) != std::string::npos || nameLower.find( "hedge" ) != std::string::npos || nameLower.find( "flower" ) != std::string::npos
                     || ( nameLower.find( "plant" ) != std::string::npos && nameLower.find( "doublesided" ) != std::string::npos ) );
            if ( cutoutHint ) {
                alphaMode = "mask";
                ++maskCount;
            }
        }

        if ( texId.empty() ) {
            // Emit 1x1 white
            const fs::path whitePath  = texDir / "tex_white.png";
            const uint8_t  white[ 4 ] = { 255, 255, 255, 255 };
            stbi_write_png( whitePath.string().c_str(), 1, 1, 4, white, 4 );
            texId = "tex_white";
            scene[ "textures" ].push_back( json{ { "id", texId }, { "path", whitePath.generic_string() } } );
        }

        json matJson{ { "id", id },
                      { "shader", "lit" },
                      { "texture", texId },
                      { "roughness", roughness },
                      { "metallic", metallic },
                      { "alpha", alpha },
                      { "alphaMode", alphaMode },
                      { "transparent", transparent },
                      { "baseColor", json::array( { baseColor.r, baseColor.g, baseColor.b, baseColor.a } ) } };
        if ( aMat->normal_texture.texture && aMat->normal_texture.texture->image && aMat->normal_texture.texture->image->uri ) {
            const fs::path normalPath = aInput.parent_path() / aMat->normal_texture.texture->image->uri;
            uint32_t       width = 0, height = 0;
            Util_BcFormat  format{};
            if ( ToLowerExt( normalPath ) == ".dds" && UtilDdsDecode::PeekHeader( normalPath.string(), width, height, format, false ) ) {
                matJson[ "normalTwoChannel" ] = format == Util_BcFormat::Bc5Unorm;
            }
        }
        matJson[ "doubleSided" ] = aMat->double_sided != 0;
        matJson[ "alphaCutoff" ] = aMat->alpha_cutoff;
        matJson[ "normalScale" ] = aMat->normal_texture.scale;
        // glTF's metallic-roughness R channel has no AO meaning without an occlusion binding.
        matJson[ "occlusionStrength" ] = aMat->occlusion_texture.texture ? aMat->occlusion_texture.scale : 0.0f;
        matJson[ "emissiveFactor" ]    = json::array( { aMat->emissive_factor[ 0 ], aMat->emissive_factor[ 1 ], aMat->emissive_factor[ 2 ] } );
        const std::pair< const char*, const cgltf_texture_view* > channels[] = { { "normalTexture", &aMat->normal_texture },
                                                                                 { "ormTexture", &aMat->pbr_metallic_roughness.metallic_roughness_texture },
                                                                                 { "emissiveTexture", &aMat->emissive_texture },
                                                                                 { "occlusionTexture", &aMat->occlusion_texture } };
        for ( const auto& channel : channels ) {
            if ( channel.second->texture ) {
                if ( channel.second->texcoord != 0 || channel.second->has_transform )
                    throw std::runtime_error( "Material requires unsupported UV set/transform: " + id );
                matJson[ channel.first ] = ensureTexture( channel.second->texture, std::string( channel.first ) == "emissiveTexture" );
            }
        }
        // ORCA README defines *_Specular as linear RGB occlusion/roughness/metalness,
        // and its normals as DirectX. FBX2glTF's Phong-derived MR factors are not PBR data.
        // Bistro v5.2 leaves all 201 Specular R channels at zero; retain their data,
        // but do not interpret that unused channel as fully occluded ambient light.
        if ( aOrcaBistro ) {
            matJson[ "normalYSign" ]  = -1.0f;
            matJson[ "roughness" ]    = 1.0f;
            matJson[ "metallic" ]     = 0.0f;
            const cgltf_texture* base = aMat->pbr_metallic_roughness.base_color_texture.texture;
            if ( base && base->image && base->image->uri ) {
                const fs::path source = aInput.parent_path() / base->image->uri;
                std::string    stem   = source.stem().string();
                const auto     suffix = stem.rfind( "_BaseColor" );
                if ( suffix != std::string::npos ) {
                    stem.resize( suffix );
                    for ( const auto& channel : { std::make_pair( "_Specular", "ormTexture" ), std::make_pair( "_Emissive", "emissiveTexture" ) } ) {
                        const fs::path path = source.parent_path() / ( stem + channel.first + ".dds" );
                        if ( !fs::exists( path ) )
                            continue;
                        const std::string channelId = "tex_" + SafeId( stem + channel.first );
                        const bool        srgb      = std::string( channel.second ) == "emissiveTexture";
                        const std::string output    = CopyOrResizeTexture( path, texDir, channelId, aTexMax, aTexconvOverride, srgb ? 1 : 0 );
                        scene[ "textures" ].push_back( json{ { "id", channelId }, { "path", output }, { "srgb", srgb } } );
                        matJson[ channel.second ] = channelId;
                        if ( !srgb ) {
                            matJson[ "roughness" ] = 1.0;
                            matJson[ "metallic" ]  = 1.0;
                        }
                    }
                }
            }
        }
        scene[ "materials" ].push_back( matJson );
        materialIdByPtr[ aMat ] = id;
        return id;
    };

    int meshCounter = 0;
    for ( cgltf_size ni = 0; ni < data->nodes_count; ++ni ) {
        const cgltf_node& node = data->nodes[ ni ];
        if ( node.mesh == nullptr ) {
            continue;
        }
        const glm::mat4 world = NodeWorld( &node );
        for ( cgltf_size pi = 0; pi < node.mesh->primitives_count; ++pi ) {
            const cgltf_primitive& prim = node.mesh->primitives[ pi ];
            if ( prim.type != cgltf_primitive_type_triangles || prim.indices == nullptr ) {
                continue;
            }

            const cgltf_accessor* posAcc = nullptr;
            const cgltf_accessor* nrmAcc = nullptr;
            const cgltf_accessor* uvAcc  = nullptr;
            for ( cgltf_size ai = 0; ai < prim.attributes_count; ++ai ) {
                const cgltf_attribute& attr = prim.attributes[ ai ];
                if ( attr.type == cgltf_attribute_type_position ) {
                    posAcc = attr.data;
                }
                else if ( attr.type == cgltf_attribute_type_normal ) {
                    nrmAcc = attr.data;
                }
                else if ( attr.type == cgltf_attribute_type_texcoord && attr.index == 0 ) {
                    uvAcc = attr.data;
                }
            }
            if ( posAcc == nullptr ) {
                continue;
            }

            Gfx_MeshCpu                                mesh;
            std::unordered_map< Gfx_Vertex, uint32_t > unique;
            const cgltf_size                           indexCount = prim.indices->count;
            for ( cgltf_size ii = 0; ii < indexCount; ++ii ) {
                const cgltf_size vi = cgltf_accessor_read_index( prim.indices, ii );
                Gfx_Vertex       vertex{};
                ReadAccessorVec3( posAcc, vi, vertex.pos );
                const glm::vec4 wp = world * glm::vec4( vertex.pos, 1.0f );
                vertex.pos         = glm::vec3( wp );
                vertex.color       = { 1, 1, 1 };
                if ( nrmAcc != nullptr ) {
                    ReadAccessorVec3( nrmAcc, vi, vertex.normal );
                    const glm::vec3 wn = glm::transpose( glm::inverse( glm::mat3( world ) ) ) * vertex.normal;
                    vertex.normal      = glm::length( wn ) > 0.f ? glm::normalize( wn ) : glm::vec3( 0, 0, 1 );
                }
                else {
                    vertex.normal = { 0, 0, 1 };
                }
                if ( uvAcc != nullptr ) {
                    ReadAccessorVec2( uvAcc, vi, vertex.texCoord );
                }
                if ( unique.count( vertex ) == 0 ) {
                    unique[ vertex ] = static_cast< uint32_t >( mesh.myVertices.size() );
                    mesh.myVertices.push_back( vertex );
                }
                mesh.myIndices.push_back( unique[ vertex ] );
            }
            if ( mesh.myVertices.empty() ) {
                continue;
            }
            if ( glm::determinant( glm::mat3( world ) ) < 0.0f ) {
                for ( size_t index = 0; index + 2 < mesh.myIndices.size(); index += 3 )
                    std::swap( mesh.myIndices[ index + 1 ], mesh.myIndices[ index + 2 ] );
            }
            if ( aAxisRemap ) {
                ApplyYUpToZUp( mesh );
            }
            {
                glm::vec3 mn = mesh.myVertices.front().pos;
                glm::vec3 mx = mn;
                for ( const Gfx_Vertex& v : mesh.myVertices ) {
                    mn = glm::min( mn, v.pos );
                    mx = glm::max( mx, v.pos );
                }
                mesh.myLocalBounds.myMin = mn;
                mesh.myLocalBounds.myMax = mx;
            }

            const std::string meshName = node.mesh->name ? node.mesh->name : "mesh";
            const std::string meshId   = SafeId( meshName + "_" + std::to_string( meshCounter++ ) );
            const fs::path    outBlob  = meshDir / ( meshId + ".smesh" );
            Gfx_MeshBlobSave( outBlob.string(), mesh );

            const std::string matId = ensureMaterial( prim.material );
            scene[ "meshes" ].push_back( json{ { "id", meshId }, { "path", outBlob.generic_string() } } );
            scene[ "logicalMeshes" ].push_back( json{ { "id", meshId }, { "lodMeshes", json::array( { meshId } ) } } );
            scene[ "entities" ].push_back(
                json{ { "logicalMesh", meshId }, { "material", matId }, { "transform", json::array( { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } ) } } );
        }
    }

    for ( auto& entity : scene[ "entities" ] ) {
        for ( const auto& material : scene[ "materials" ] ) {
            if ( material[ "id" ] == entity[ "material" ] && material.value( "transparent", false ) )
                entity[ "renderFlags" ] = "transparent";
        }
    }

    std::cout << "[MeshImport] glTF primitives=" << meshCounter << " materials=" << scene[ "materials" ].size() << " textures=" << scene[ "textures" ].size()
              << " transparent=" << transparentCount << " mask=" << maskCount << "\n";

    if ( aSceneOut != nullptr ) {
        *aSceneOut = std::move( scene );
    }

    cgltf_free( data );
    return 0;
}

// Bake compatible static primitives into bounded spatial cells. Keep reference blobs
// and transparent/dynamic/LOD entities unchanged for visual A/B and sorting.
void BatchStaticScene( json& scene, const fs::path& outDir, float cellSize ) {
    if ( !std::isfinite( cellSize ) || cellSize <= 0.0f )
        throw std::runtime_error( "batch cell must be positive" );
    fs::create_directories( outDir );
    const json                              identity = json::array( { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } );
    std::unordered_map< std::string, json > meshes, logicals, materials;
    for ( const auto& item : scene.at( "meshes" ) )
        meshes[ item.at( "id" ).get< std::string >() ] = item;
    for ( const auto& item : scene.at( "logicalMeshes" ) )
        logicals[ item.at( "id" ).get< std::string >() ] = item;
    for ( const auto& item : scene.at( "materials" ) )
        materials[ item.at( "id" ).get< std::string >() ] = item;
    struct Batch {
        Gfx_MeshCpu mesh;
        json        entity;
    };
    std::vector< Batch >                      batches;
    std::unordered_map< std::string, size_t > byKey;
    json                                      entities      = json::array();
    const size_t                              originalCount = scene.at( "entities" ).size();
    for ( const auto& entity : scene.at( "entities" ) ) {
        const auto& logical  = logicals.at( entity.at( "logicalMesh" ).get< std::string >() );
        const auto& material = materials.at( entity.at( "material" ).get< std::string >() );
        if ( entity.at( "transform" ) != identity || logical.at( "lodMeshes" ).size() != 1 || material.value( "transparent", false )
             || material.value( "alphaMode", std::string{} ) == "blend" || entity.value( "renderFlags", json( "opaque" ) ) != json( "opaque" ) ) {
            entities.push_back( entity );
            continue;
        }
        Gfx_MeshCpu mesh;
        Gfx_MeshBlobLoad( meshes.at( logical.at( "lodMeshes" ).at( 0 ).get< std::string >() ).at( "path" ).get< std::string >(), mesh );
        glm::vec3  center        = ( mesh.myLocalBounds.myMin + mesh.myLocalBounds.myMax ) * 0.5f;
        glm::ivec3 cell          = glm::ivec3( glm::floor( center / cellSize ) );
        json       compatibility = entity;
        compatibility.erase( "logicalMesh" );
        const std::string key   = compatibility.dump() + ":" + std::to_string( cell.x ) + ":" + std::to_string( cell.y ) + ":" + std::to_string( cell.z );
        auto              found = byKey.find( key );
        size_t            index;
        if ( found == byKey.end() || batches[ found->second ].mesh.myVertices.size() + mesh.myVertices.size() > 262144 ) {
            index        = batches.size();
            byKey[ key ] = index;
            batches.push_back( { {}, entity } );
            batches.back().mesh.myLocalBounds = mesh.myLocalBounds;
        }
        else
            index = found->second;
        auto&    target = batches[ index ].mesh;
        uint32_t offset = static_cast< uint32_t >( target.myVertices.size() );
        target.myVertices.insert( target.myVertices.end(), mesh.myVertices.begin(), mesh.myVertices.end() );
        for ( uint32_t vertex : mesh.myIndices )
            target.myIndices.push_back( vertex + offset );
        target.myLocalBounds.myMin = glm::min( target.myLocalBounds.myMin, mesh.myLocalBounds.myMin );
        target.myLocalBounds.myMax = glm::max( target.myLocalBounds.myMax, mesh.myLocalBounds.myMax );
    }
    // Retain only resources referenced by preserved entities; merged blobs have unique ids.
    json                                    retainedMeshes = json::array(), retainedLogical = json::array();
    std::unordered_map< std::string, bool > retained;
    for ( const auto& entity : entities ) {
        std::string id = entity.at( "logicalMesh" );
        if ( retained.emplace( id, true ).second ) {
            retainedLogical.push_back( logicals.at( id ) );
            for ( const auto& meshId : logicals.at( id ).at( "lodMeshes" ) )
                retainedMeshes.push_back( meshes.at( meshId.get< std::string >() ) );
        }
    }
    for ( size_t i = 0; i < batches.size(); ++i ) {
        std::string id   = "static_batch_" + std::to_string( i );
        fs::path    path = fs::absolute( outDir / ( id + ".smesh" ) );
        Gfx_MeshBlobSave( path.string(), batches[ i ].mesh );
        Gfx_MeshBlobVerifyFile( path.string() );
        retainedMeshes.push_back( json{ { "id", id }, { "path", path.generic_string() } } );
        retainedLogical.push_back( json{ { "id", id }, { "lodMeshes", json::array( { id } ) } } );
        batches[ i ].entity[ "logicalMesh" ] = id;
        entities.push_back( batches[ i ].entity );
    }
    scene[ "meshes" ]        = retainedMeshes;
    scene[ "logicalMeshes" ] = retainedLogical;
    scene[ "entities" ]      = entities;
    std::cout << "[MeshImport] static batching: " << originalCount << " -> " << entities.size() << " entities, cell=" << cellSize << "m\n";
}

}  // namespace

int main( int argc, char** argv ) {
    std::string input;
    std::string outDir;
    std::string meshId;
    std::string batchObjDir;
    std::string sceneOut;
    std::string verifyPath;
    std::string texconvPath;
    int         texMax     = 1024;
    bool        axisRemap  = false;
    bool        orcaBistro = false;
    float       batchCell  = 0.0f;

    for ( int i = 1; i < argc; ++i ) {
        const std::string arg  = argv[ i ];
        auto              need = [ & ]( const char* aName ) -> std::string {
            if ( i + 1 >= argc ) {
                throw std::runtime_error( std::string( "missing value for " ) + aName );
            }
            return argv[ ++i ];
        };
        try {
            if ( arg == "--help" || arg == "-h" ) {
                PrintUsage();
                return 0;
            }
            if ( arg == "--input" ) {
                input = need( "--input" );
            }
            else if ( arg == "--out-dir" ) {
                outDir = need( "--out-dir" );
            }
            else if ( arg == "--mesh-id" ) {
                meshId = need( "--mesh-id" );
            }
            else if ( arg == "--batch-obj-dir" ) {
                batchObjDir = need( "--batch-obj-dir" );
            }
            else if ( arg == "--tex-max" ) {
                texMax = std::stoi( need( "--tex-max" ) );
            }
            else if ( arg == "--texconv" ) {
                texconvPath = need( "--texconv" );
            }
            else if ( arg == "--scene-out" ) {
                sceneOut = need( "--scene-out" );
            }
            else if ( arg == "--verify" ) {
                verifyPath = need( "--verify" );
            }
            else if ( arg == "--batch-cell" ) {
                batchCell = std::stof( need( "--batch-cell" ) );
            }
            else if ( arg == "--orca-bistro" ) {
                orcaBistro = true;
            }
            else if ( arg == "--axis-y-up-to-z-up" ) {
                axisRemap = true;
            }
            else {
                std::cerr << "Unknown arg: " << arg << "\n";
                PrintUsage();
                return 2;
            }
        }
        catch ( const std::exception& e ) {
            std::cerr << e.what() << "\n";
            return 2;
        }
    }

    try {
        if ( !verifyPath.empty() ) {
            Gfx_MeshBlobVerifyFile( verifyPath );
            std::cout << "[MeshImport] verify OK: " << verifyPath << "\n";
            return 0;
        }

        if ( !batchObjDir.empty() ) {
            if ( outDir.empty() ) {
                std::cerr << "--batch-obj-dir requires --out-dir\n";
                return 2;
            }
            json scene;
            scene[ "meshes" ] = json::array();
            for ( const fs::directory_entry& e : fs::directory_iterator( batchObjDir ) ) {
                if ( !e.is_regular_file() || ToLowerExt( e.path() ) != ".obj" ) {
                    continue;
                }
                const std::string id = SafeId( e.path().stem().string() );
                if ( ImportObjFile( e.path(), outDir, id, axisRemap, &scene ) != 0 ) {
                    return 1;
                }
            }
            if ( !sceneOut.empty() ) {
                std::ofstream out( sceneOut );
                out << scene.dump( 2 );
            }
            return 0;
        }

        if ( input.empty() || outDir.empty() ) {
            PrintUsage();
            return 2;
        }

        const fs::path    inPath( input );
        const std::string ext = ToLowerExt( inPath );
        json              scene;

        int rc = 0;
        if ( ext == ".obj" ) {
            const std::string id = meshId.empty() ? SafeId( inPath.stem().string() ) : SafeId( meshId );
            rc                   = ImportObjFile( inPath, outDir, id, axisRemap, &scene );
        }
        else if ( ext == ".json" && batchCell > 0.0f ) {
            std::ifstream source( inPath );
            source >> scene;
        }
        else if ( ext == ".gltf" || ext == ".glb" ) {
            rc = ImportGltfFile( inPath, outDir, texMax, axisRemap, orcaBistro, &scene, fs::path( texconvPath ) );
        }
        else {
            std::cerr << "Unsupported input extension: " << ext << "\n";
            return 2;
        }

        if ( rc == 0 && batchCell > 0.0f )
            BatchStaticScene( scene, outDir, batchCell );
        if ( rc == 0 && !sceneOut.empty() ) {
            std::ofstream out( sceneOut );
            out << scene.dump( 2 );
            std::cout << "[MeshImport] wrote scene fragment " << sceneOut << "\n";
        }
        return rc;
    }
    catch ( const std::exception& e ) {
        std::cerr << "[MeshImport] ERROR: " << e.what() << "\n";
        return 1;
    }
}
