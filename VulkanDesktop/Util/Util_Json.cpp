#include "Util_Json.h"

#include <glm/gtc/type_ptr.hpp>

#include <array>
#include <fstream>
#include <stdexcept>

namespace UtilJson {
namespace {

    std::string TagPrefix( const char* aTag ) {
        return aTag ? std::string( aTag ) + " " : std::string();
    }

}  // namespace

[[noreturn]] void Fail( const char* aTag, const std::string& aMessage ) {
    throw std::runtime_error( TagPrefix( aTag ) + aMessage );
}

Json ParseFile( const std::filesystem::path& aPath, const char* aTag ) {
    std::ifstream file( aPath );
    if ( !file.is_open() ) {
        Fail( aTag, "Could not open JSON file: " + aPath.string() );
    }

    Json root;
    try {
        file >> root;
    }
    catch ( const Json::exception& e ) {
        Fail( aTag, "Invalid JSON in " + aPath.string() + ": " + e.what() );
    }
    return root;
}

Json ParseText( const std::string& aText, const char* aSourceLabel, const char* aTag ) {
    try {
        return Json::parse( aText );
    }
    catch ( const Json::parse_error& e ) {
        Fail( aTag, std::string( "JSON parse error in " ) + aSourceLabel + ": " + e.what() );
    }
}

void RequireObject( const Json& aJson, const char* aLabel, const char* aTag ) {
    if ( !aJson.is_object() ) {
        Fail( aTag, std::string( "Expected object for " ) + aLabel );
    }
}

void RequireArray( const Json& aJson, const char* aLabel, const char* aTag ) {
    if ( !aJson.is_array() ) {
        Fail( aTag, std::string( "Expected array for " ) + aLabel );
    }
}

std::string RequireString( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) || !aJson[ aField ].is_string() ) {
        Fail( aTag, std::string( "Missing or invalid string '" ) + aField + "' in " + aContext );
    }
    return aJson[ aField ].get< std::string >();
}

void RequireUniqueId( std::unordered_set< std::string >& aSeen, const std::string& aId, const char* aSection, const char* aTag ) {
    if ( !aSeen.insert( aId ).second ) {
        Fail( aTag, std::string( "Duplicate id '" ) + aId + "' in " + aSection );
    }
}

float RequireNumber( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) || !aJson[ aField ].is_number() ) {
        Fail( aTag, std::string( "Missing or invalid number '" ) + aField + "' in " + aContext );
    }
    return aJson[ aField ].get< float >();
}

bool RequireBool( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) || !aJson[ aField ].is_boolean() ) {
        Fail( aTag, std::string( "Missing or invalid bool '" ) + aField + "' in " + aContext );
    }
    return aJson[ aField ].get< bool >();
}

uint32_t RequireUint( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) || !aJson[ aField ].is_number_unsigned() ) {
        Fail( aTag, std::string( "Missing or invalid unsigned '" ) + aField + "' in " + aContext );
    }
    return aJson[ aField ].get< uint32_t >();
}

float NumberOr( const Json& aJson, const char* aField, float aDefault, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        return aDefault;
    }
    if ( !aJson[ aField ].is_number() ) {
        Fail( aTag, std::string( "'" ) + aField + "' must be numeric in " + aContext );
    }
    return aJson[ aField ].get< float >();
}

bool BoolOr( const Json& aJson, const char* aField, bool aDefault, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        return aDefault;
    }
    if ( !aJson[ aField ].is_boolean() ) {
        Fail( aTag, std::string( "'" ) + aField + "' must be boolean in " + aContext );
    }
    return aJson[ aField ].get< bool >();
}

uint32_t UintOr( const Json& aJson, const char* aField, uint32_t aDefault, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        return aDefault;
    }
    if ( !aJson[ aField ].is_number_unsigned() ) {
        Fail( aTag, std::string( "'" ) + aField + "' must be unsigned integer in " + aContext );
    }
    return aJson[ aField ].get< uint32_t >();
}

std::string StringOr( const Json& aJson, const char* aField, std::string aDefault, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        return aDefault;
    }
    if ( !aJson[ aField ].is_string() ) {
        Fail( aTag, std::string( "'" ) + aField + "' must be a string in " + aContext );
    }
    return aJson[ aField ].get< std::string >();
}

glm::vec3 RequireVec3Field( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        Fail( aTag, std::string( "Missing " ) + aField + " in " + aContext );
    }
    const Json& arr = aJson[ aField ];
    RequireArray( arr, aContext, aTag );
    if ( arr.size() != 3 ) {
        Fail( aTag, std::string( aField ) + " must have 3 floats in " + aContext );
    }
    glm::vec3 out{};
    for ( size_t i = 0; i < 3; ++i ) {
        if ( !arr[ i ].is_number() ) {
            Fail( aTag, std::string( aField ) + " entries must be numeric in " + aContext );
        }
        out[ static_cast< int >( i ) ] = arr[ i ].get< float >();
    }
    return out;
}

glm::vec4 RequireVec4Field( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        Fail( aTag, std::string( "Missing " ) + aField + " in " + aContext );
    }
    const Json& arr = aJson[ aField ];
    RequireArray( arr, aContext, aTag );
    if ( arr.size() != 4 ) {
        Fail( aTag, std::string( aField ) + " must have 4 floats in " + aContext );
    }
    glm::vec4 out{};
    for ( size_t i = 0; i < 4; ++i ) {
        if ( !arr[ i ].is_number() ) {
            Fail( aTag, std::string( aField ) + " entries must be numeric in " + aContext );
        }
        out[ static_cast< int >( i ) ] = arr[ i ].get< float >();
    }
    return out;
}

glm::mat4 RequireMat4ColumnMajor( const Json& aJson, const char* aContext, const char* aTag ) {
    RequireArray( aJson, aContext, aTag );
    if ( aJson.size() != 16 ) {
        Fail( aTag, std::string( "mat4 must have 16 floats in " ) + aContext );
    }
    std::array< float, 16 > values{};
    for ( size_t i = 0; i < 16; ++i ) {
        if ( !aJson[ i ].is_number() ) {
            Fail( aTag, std::string( "mat4 entry must be numeric in " ) + aContext );
        }
        values[ i ] = aJson[ i ].get< float >();
    }
    return glm::make_mat4( values.data() );
}

glm::vec4 RequireColorRgbOrRgba( const Json& aJson, const char* aLabel, const char* aTag ) {
    RequireArray( aJson, aLabel, aTag );
    if ( aJson.size() != 3 && aJson.size() != 4 ) {
        Fail( aTag, std::string( aLabel ) + " must have 3 or 4 floats" );
    }
    glm::vec4 out{ 1.0f };
    for ( size_t i = 0; i < aJson.size(); ++i ) {
        if ( !aJson[ i ].is_number() ) {
            Fail( aTag, std::string( aLabel ) + " entries must be numeric" );
        }
        out[ static_cast< int >( i ) ] = aJson[ i ].get< float >();
    }
    if ( aJson.size() == 3 ) {
        out.a = 1.0f;
    }
    return out;
}

std::vector< std::string > RequireStringArray( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        Fail( aTag, std::string( aContext ) + " requires " + aField + " array" );
    }
    const Json& arr = aJson[ aField ];
    RequireArray( arr, ( std::string( aContext ) + "." + aField ).c_str(), aTag );
    std::vector< std::string > out;
    out.reserve( arr.size() );
    for ( const Json& entry : arr ) {
        if ( !entry.is_string() ) {
            Fail( aTag, std::string( aContext ) + "." + aField + " entries must be strings" );
        }
        out.push_back( entry.get< std::string >() );
    }
    return out;
}

std::vector< float > NumberArrayOrEmpty( const Json& aJson, const char* aField, const char* aContext, const char* aTag ) {
    if ( !aJson.contains( aField ) ) {
        return {};
    }
    const Json& arr = aJson[ aField ];
    RequireArray( arr, ( std::string( aContext ) + "." + aField ).c_str(), aTag );
    std::vector< float > out;
    out.reserve( arr.size() );
    for ( const Json& entry : arr ) {
        if ( !entry.is_number() ) {
            Fail( aTag, std::string( aField ) + " entries must be numeric in " + aContext );
        }
        out.push_back( entry.get< float >() );
    }
    return out;
}

}  // namespace UtilJson
