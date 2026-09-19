#include "Gfx_SceneLoader.h"

#include "../../Util/Util_Json.h"
#include "../../Util/Util_Loader.h"
#include "../../Util/Util_Logger.h"

#include <stdexcept>
#include <string>
#include <unordered_set>

namespace {

using Json                 = UtilJson::Json;
constexpr const char* kTag = "[SCENE]";

uint32_t ParseAlphaMode( const Json& aMaterialJson ) {
    if ( !aMaterialJson.contains( "alphaMode" ) ) {
        return 0;
    }
    if ( !aMaterialJson[ "alphaMode" ].is_string() ) {
        UtilJson::Fail( kTag, "materials[].alphaMode must be string (opaque|mask|blend)" );
    }
    const std::string value = aMaterialJson[ "alphaMode" ].get< std::string >();
    if ( value == "opaque" ) {
        return 0;
    }
    if ( value == "mask" ) {
        return 1;
    }
    if ( value == "blend" ) {
        return 2;
    }
    UtilJson::Fail( kTag, "Unknown materials[].alphaMode: " + value );
}

glm::vec4 ParseBaseColor( const Json& aMaterialJson ) {
    if ( !aMaterialJson.contains( "baseColor" ) ) {
        return glm::vec4( 1.0f );
    }
    return UtilJson::RequireColorRgbOrRgba( aMaterialJson[ "baseColor" ], "materials[].baseColor", kTag );
}

Gfx_RenderFlags ParseRenderFlags( const Json& aEntityJson ) {
    if ( !aEntityJson.contains( "renderFlags" ) ) {
        return Gfx_RenderOpaque;
    }
    const Json& flags = aEntityJson[ "renderFlags" ];
    if ( flags.is_string() ) {
        const std::string value = flags.get< std::string >();
        if ( value == "opaque" ) {
            return Gfx_RenderOpaque;
        }
        if ( value == "transparent" ) {
            return Gfx_RenderTransparent;
        }
        UtilJson::Fail( kTag, "Unknown renderFlags string: " + value );
    }
    if ( flags.is_number_unsigned() ) {
        return static_cast< Gfx_RenderFlags >( flags.get< uint32_t >() );
    }
    UtilJson::Fail( kTag, "renderFlags must be string or unsigned integer" );
}

void ParseShaders( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "shaders" ) ) {
        return;
    }
    UtilJson::RequireObject( aRoot[ "shaders" ], "shaders", kTag );
    for ( auto it = aRoot[ "shaders" ].begin(); it != aRoot[ "shaders" ].end(); ++it ) {
        UtilJson::RequireObject( it.value(), ( "shader '" + it.key() + "'" ).c_str(), kTag );
        Gfx_SceneShaderPair pair{};
        pair.myVertPath = UtilJson::RequireString( it.value(), "vert", it.key().c_str(), kTag );
        pair.myFragPath = UtilJson::RequireString( it.value(), "frag", it.key().c_str(), kTag );
        aOut.myShaders.emplace( it.key(), std::move( pair ) );
    }
}

void ParseMeshes( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "meshes" ) ) {
        return;
    }
    UtilJson::RequireArray( aRoot[ "meshes" ], "meshes", kTag );
    std::unordered_set< std::string > seenIds;
    for ( const Json& entry : aRoot[ "meshes" ] ) {
        UtilJson::RequireObject( entry, "meshes[]", kTag );
        Gfx_SceneMeshEntry mesh{};
        mesh.myId   = UtilJson::RequireString( entry, "id", "meshes[]", kTag );
        mesh.myPath = UtilJson::RequireString( entry, "path", "meshes[]", kTag );
        UtilJson::RequireUniqueId( seenIds, mesh.myId, "meshes", kTag );
        aOut.myMeshes.push_back( std::move( mesh ) );
    }
}

void ParseTextures( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "textures" ) ) {
        return;
    }
    UtilJson::RequireArray( aRoot[ "textures" ], "textures", kTag );
    std::unordered_set< std::string > seenIds;
    for ( const Json& entry : aRoot[ "textures" ] ) {
        UtilJson::RequireObject( entry, "textures[]", kTag );
        Gfx_SceneTextureEntry texture{};
        texture.myId   = UtilJson::RequireString( entry, "id", "textures[]", kTag );
        texture.myPath = UtilJson::RequireString( entry, "path", "textures[]", kTag );
        texture.mySrgb = entry.contains( "srgb" ) ? ( entry.at( "srgb" ).get< bool >() ? 1 : 0 ) : -1;
        UtilJson::RequireUniqueId( seenIds, texture.myId, "textures", kTag );
        aOut.myTextures.push_back( std::move( texture ) );
    }
}

void ParseLogicalMeshes( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "logicalMeshes" ) ) {
        return;
    }
    UtilJson::RequireArray( aRoot[ "logicalMeshes" ], "logicalMeshes", kTag );
    std::unordered_set< std::string > seenIds;
    for ( const Json& entry : aRoot[ "logicalMeshes" ] ) {
        UtilJson::RequireObject( entry, "logicalMeshes[]", kTag );
        Gfx_SceneLogicalMeshEntry logical{};
        logical.myId = UtilJson::RequireString( entry, "id", "logicalMeshes[]", kTag );
        UtilJson::RequireUniqueId( seenIds, logical.myId, "logicalMeshes", kTag );
        logical.myLodMeshes    = UtilJson::RequireStringArray( entry, "lodMeshes", "logicalMeshes[]", kTag );
        logical.myLodDistances = UtilJson::NumberArrayOrEmpty( entry, "lodDistances", "logicalMeshes[]", kTag );
        aOut.myLogicalMeshes.push_back( std::move( logical ) );
    }
}

void ParseMaterials( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "materials" ) ) {
        return;
    }
    UtilJson::RequireArray( aRoot[ "materials" ], "materials", kTag );
    std::unordered_set< std::string > seenIds;
    for ( const Json& entry : aRoot[ "materials" ] ) {
        UtilJson::RequireObject( entry, "materials[]", kTag );
        Gfx_SceneMaterialEntry material{};
        material.myId        = UtilJson::RequireString( entry, "id", "materials[]", kTag );
        material.myShaderId  = UtilJson::RequireString( entry, "shader", "materials[]", kTag );
        material.myTextureId = UtilJson::RequireString( entry, "texture", "materials[]", kTag );
        UtilJson::RequireUniqueId( seenIds, material.myId, "materials", kTag );
        material.myBaseColorFactor  = ParseBaseColor( entry );
        material.myNormalTexture    = entry.value( "normalTexture", std::string{} );
        material.myOrmTexture       = entry.value( "ormTexture", std::string{} );
        material.myEmissiveTexture  = entry.value( "emissiveTexture", std::string{} );
        material.myOcclusionTexture = entry.value( "occlusionTexture", std::string{} );
        material.myChannels.mySurface =
            glm::vec4( entry.value( "alphaCutoff", 0.5f ), entry.value( "normalScale", 1.0f ), entry.value( "normalYSign", 1.0f ), entry.value( "occlusionStrength", 1.0f ) );
        if ( entry.contains( "emissiveFactor" ) ) {
            const auto& factor = entry.at( "emissiveFactor" );
            if ( !factor.is_array() || factor.size() != 3 )
                UtilJson::Fail( kTag, "emissiveFactor must contain three numbers" );
            material.myChannels.myEmissiveFactor = glm::vec4( factor.at( 0 ).get< float >(), factor.at( 1 ).get< float >(), factor.at( 2 ).get< float >(), 1.0f );
        }
        material.myChannels.myEmissiveFactor.w = ( entry.value( "normalTwoChannel", false ) ? 1.0f : 0.0f ) + ( entry.value( "doubleSided", false ) ? 2.0f : 0.0f );
        material.myRoughness                   = UtilJson::NumberOr( entry, "roughness", material.myRoughness, "materials[]", kTag );
        material.myMetallic                    = UtilJson::NumberOr( entry, "metallic", material.myMetallic, "materials[]", kTag );
        material.myAlpha                       = UtilJson::NumberOr( entry, "alpha", material.myAlpha, "materials[]", kTag );
        material.myAlphaMode                   = ParseAlphaMode( entry );
        material.myIsTransparent               = UtilJson::BoolOr( entry, "transparent", false, "materials[]", kTag );
        if ( material.myIsTransparent && !entry.contains( "alphaMode" ) ) {
            material.myAlphaMode = 2;  // blend when transparent flag set without explicit alphaMode
        }
        aOut.myMaterials.push_back( std::move( material ) );
    }
}

void ParseEntities( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "entities" ) ) {
        return;
    }
    UtilJson::RequireArray( aRoot[ "entities" ], "entities", kTag );
    for ( size_t i = 0; i < aRoot[ "entities" ].size(); ++i ) {
        const Json& entry = aRoot[ "entities" ][ i ];
        UtilJson::RequireObject( entry, "entities[]", kTag );
        const std::string context = "entities[" + std::to_string( i ) + "]";

        Gfx_SceneEntityEntry entity{};
        entity.myLogicalMeshId = UtilJson::RequireString( entry, "logicalMesh", context.c_str(), kTag );
        entity.myMaterialId    = UtilJson::RequireString( entry, "material", context.c_str(), kTag );
        if ( !entry.contains( "transform" ) ) {
            UtilJson::Fail( kTag, "Missing transform in " + context );
        }
        entity.myTransform   = UtilJson::RequireMat4ColumnMajor( entry[ "transform" ], context.c_str(), kTag );
        entity.myRenderFlags = ParseRenderFlags( entry );
        entity.myLayerMask   = UtilJson::UintOr( entry, "layerMask", entity.myLayerMask, context.c_str(), kTag );
        entity.myLodBias     = UtilJson::NumberOr( entry, "lodBias", entity.myLodBias, context.c_str(), kTag );
        aOut.myEntities.push_back( std::move( entity ) );
    }
}

void ParseObjective( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "objective" ) ) {
        return;
    }
    const Json& objective = aRoot[ "objective" ];
    UtilJson::RequireObject( objective, "objective", kTag );

    const std::string type = UtilJson::RequireString( objective, "type", "objective", kTag );
    if ( type == "reach" ) {
        aOut.myObjective.myType = Gfx_SceneObjectiveType::Reach;
    }
    else {
        UtilJson::Fail( kTag, "objective.type '" + type + "' is not supported (expected 'reach')" );
    }

    aOut.myObjective.myTargetPosition   = UtilJson::RequireVec3Field( objective, "position", "objective", kTag );
    aOut.myObjective.myRadius           = UtilJson::NumberOr( objective, "radius", aOut.myObjective.myRadius, "objective", kTag );
    aOut.myObjective.myTimeLimitSeconds = UtilJson::NumberOr( objective, "timeLimitSeconds", aOut.myObjective.myTimeLimitSeconds, "objective", kTag );
}

void ParseCameras( const Json& aRoot, Gfx_SceneDesc& aOut ) {
    if ( !aRoot.contains( "cameras" ) ) {
        return;
    }
    UtilJson::RequireArray( aRoot[ "cameras" ], "cameras", kTag );
    std::unordered_set< std::string > seenIds;
    for ( size_t i = 0; i < aRoot[ "cameras" ].size(); ++i ) {
        const Json& entry = aRoot[ "cameras" ][ i ];
        UtilJson::RequireObject( entry, "cameras[]", kTag );
        const std::string context = "cameras[" + std::to_string( i ) + "]";

        Gfx_SceneCameraEntry camera{};
        camera.myId       = UtilJson::RequireString( entry, "id", context.c_str(), kTag );
        camera.myEye      = UtilJson::RequireVec3Field( entry, "eye", context.c_str(), kTag );
        camera.myCenter   = UtilJson::RequireVec3Field( entry, "center", context.c_str(), kTag );
        camera.myUp       = UtilJson::RequireVec3Field( entry, "up", context.c_str(), kTag );
        camera.myViewport = UtilJson::RequireVec4Field( entry, "viewport", context.c_str(), kTag );
        UtilJson::RequireUniqueId( seenIds, camera.myId, "cameras", kTag );
        camera.myFovYDeg   = UtilJson::NumberOr( entry, "fovDeg", camera.myFovYDeg, "cameras[]", kTag );
        camera.myLayerMask = UtilJson::UintOr( entry, "layerMask", camera.myLayerMask, "cameras[]", kTag );
        aOut.myCameras.push_back( std::move( camera ) );
    }
}

}  // namespace

Gfx_SceneDesc Gfx_LoadSceneDesc( const std::filesystem::path& aAssetRoot, const std::string& aLogicalPath ) {
    const std::string resolved = UtilLoader::ResolvePath( aAssetRoot, aLogicalPath );
    UtilLogger::Info( "SCENE", "Loading scene: " + aLogicalPath + " -> " + resolved );

    const std::vector< char > bytes = UtilLoader::ReadFile( aAssetRoot, aLogicalPath );
    const std::string         text( bytes.begin(), bytes.end() );
    const Json                root = UtilJson::ParseText( text, aLogicalPath.c_str(), "[SCENE]" );

    UtilJson::RequireObject( root, "root", "[SCENE]" );

    Gfx_SceneDesc scene{};
    scene.myVersion = UtilJson::RequireUint( root, "version", "root", "[SCENE]" );
    if ( scene.myVersion != kGfxSceneFormatVersion ) {
        UtilJson::Fail( "[SCENE]", "Unsupported scene version " + std::to_string( scene.myVersion ) + " (expected " + std::to_string( kGfxSceneFormatVersion ) + ")" );
    }
    scene.myName = UtilJson::StringOr( root, "name", {}, "root", "[SCENE]" );

    ParseShaders( root, scene );
    ParseLogicalMeshes( root, scene );
    ParseMeshes( root, scene );
    ParseTextures( root, scene );
    ParseMaterials( root, scene );
    ParseEntities( root, scene );
    ParseObjective( root, scene );
    ParseCameras( root, scene );

    UtilLogger::Info( "SCENE", "Parsed scene v" + std::to_string( scene.myVersion ) + " name='" + scene.myName
                                   + "' logicalMeshes=" + std::to_string( scene.myLogicalMeshes.size() ) + " meshes=" + std::to_string( scene.myMeshes.size() )
                                   + " textures=" + std::to_string( scene.myTextures.size() ) + " materials=" + std::to_string( scene.myMaterials.size() )
                                   + " entities=" + std::to_string( scene.myEntities.size() ) + " cameras=" + std::to_string( scene.myCameras.size() ) );
    return scene;
}
