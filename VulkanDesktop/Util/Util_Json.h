#pragma once

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

// Typed JSON require/get helpers for asset/config parsers. Errors throw std::runtime_error
// prefixed with aTag (e.g. "[SCENE]", "[CONFIG]").
namespace UtilJson {

using Json = nlohmann::json;

[[noreturn]] void Fail( const char* aTag, const std::string& aMessage );

// Open + parse. Throws on missing file or nlohmann parse errors (aSourceLabel used in messages).
Json ParseFile( const std::filesystem::path& aPath, const char* aTag );
Json ParseText( const std::string& aText, const char* aSourceLabel, const char* aTag );

void        RequireObject( const Json& aJson, const char* aLabel, const char* aTag );
void        RequireArray( const Json& aJson, const char* aLabel, const char* aTag );
std::string RequireString( const Json& aJson, const char* aField, const char* aContext, const char* aTag );
void        RequireUniqueId( std::unordered_set< std::string >& aSeen, const std::string& aId, const char* aSection, const char* aTag );

float    RequireNumber( const Json& aJson, const char* aField, const char* aContext, const char* aTag );
bool     RequireBool( const Json& aJson, const char* aField, const char* aContext, const char* aTag );
uint32_t RequireUint( const Json& aJson, const char* aField, const char* aContext, const char* aTag );

// Missing field → default; present but wrong type → throw.
float       NumberOr( const Json& aJson, const char* aField, float aDefault, const char* aContext, const char* aTag );
bool        BoolOr( const Json& aJson, const char* aField, bool aDefault, const char* aContext, const char* aTag );
uint32_t    UintOr( const Json& aJson, const char* aField, uint32_t aDefault, const char* aContext, const char* aTag );
std::string StringOr( const Json& aJson, const char* aField, std::string aDefault, const char* aContext, const char* aTag );

glm::vec3 RequireVec3Field( const Json& aJson, const char* aField, const char* aContext, const char* aTag );
glm::vec4 RequireVec4Field( const Json& aJson, const char* aField, const char* aContext, const char* aTag );

// CONTRACT: 16 floats in glm column-major order (same as glm::value_ptr(mat4)).
glm::mat4 RequireMat4ColumnMajor( const Json& aJson, const char* aContext, const char* aTag );

// RGB (a=1) or RGBA float array.
glm::vec4 RequireColorRgbOrRgba( const Json& aJson, const char* aLabel, const char* aTag );

std::vector< std::string > RequireStringArray( const Json& aJson, const char* aField, const char* aContext, const char* aTag );
// Missing field → empty; present but wrong type → throw.
std::vector< float > NumberArrayOrEmpty( const Json& aJson, const char* aField, const char* aContext, const char* aTag );

}  // namespace UtilJson
