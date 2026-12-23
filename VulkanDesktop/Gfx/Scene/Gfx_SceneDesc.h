#include "../../RenderContract/Gpu_MaterialParams.h"
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "../Gfx_RenderFlags.h"

// Canonical on-disk scene description (AoS, string ids). Parsed from Data/Scenes/*.json.
// Hydration into Gfx_SceneSoA + resource table ids is scene-load Phase C (not here).

inline constexpr uint32_t    kGfxSceneFormatVersion      = 1;
inline constexpr const char* kGfxDefaultSceneLogicalPath = "Data/Scenes/sponza.json";

struct Gfx_SceneShaderPair {
    std::string myVertPath;
    std::string myFragPath;
};

struct Gfx_SceneMeshEntry {
    std::string myId;
    std::string myPath;
};

struct Gfx_SceneTextureEntry {
    std::string myId;
    std::string myPath;
    int         mySrgb = -1;  // -1 legacy auto, 0 linear data, 1 sRGB color
};

struct Gfx_SceneMaterialEntry {
    std::string          myId;
    std::string          myShaderId;
    std::string          myTextureId;
    glm::vec4            myBaseColorFactor{ 1.0f };
    float                myRoughness     = 0.5f;
    float                myMetallic      = 0.0f;
    float                myAlpha         = 1.0f;
    uint32_t             myAlphaMode     = 0;  // Gfx_MaterialAlphaMode
    bool                 myIsTransparent = false;
    Gpu_MaterialChannels myChannels{};
    std::string          myNormalTexture, myOrmTexture, myEmissiveTexture, myOcclusionTexture;
};

struct Gfx_SceneLogicalMeshEntry {
    std::string                myId;
    std::vector< std::string > myLodMeshes;
    std::vector< float >       myLodDistances;
};

struct Gfx_SceneEntityEntry {
    std::string     myLogicalMeshId;  // Key in Gfx_SceneLogicalMeshEntry::myId → SoA logical mesh index.
    std::string     myMaterialId;
    glm::mat4       myTransform{ 1.0f };
    Gfx_RenderFlags myRenderFlags = Gfx_RenderOpaque;
    uint32_t        myLayerMask   = 0xFFFFFFFFu;
    float           myLodBias     = 0.0f;
};

enum class Gfx_SceneObjectiveType : uint8_t {
    None  = 0,
    Reach = 1,
};

struct Gfx_SceneObjectiveDesc {
    Gfx_SceneObjectiveType myType = Gfx_SceneObjectiveType::None;
    glm::vec3              myTargetPosition{ 0.0f };
    float                  myRadius           = 4.0f;
    float                  myTimeLimitSeconds = 120.0f;
};

struct Gfx_SceneCameraEntry {
    std::string myId;
    glm::vec3   myEye{ 0.0f, 0.0f, 0.0f };
    glm::vec3   myCenter{ 0.0f, 0.0f, -1.0f };
    glm::vec3   myUp{ 0.0f, 0.0f, 1.0f };
    float       myFovYDeg = 45.0f;
    // Normalized viewport (x, y, width, height) in [0, 1].
    glm::vec4 myViewport{ 0.0f, 0.0f, 1.0f, 1.0f };
    uint32_t  myLayerMask = 0xFFFFFFFFu;
};

struct Gfx_SceneDesc {
    uint32_t                                               myVersion = 0;
    std::string                                            myName;
    std::unordered_map< std::string, Gfx_SceneShaderPair > myShaders;
    std::vector< Gfx_SceneLogicalMeshEntry >               myLogicalMeshes;
    std::vector< Gfx_SceneMeshEntry >                      myMeshes;
    std::vector< Gfx_SceneTextureEntry >                   myTextures;
    std::vector< Gfx_SceneMaterialEntry >                  myMaterials;
    std::vector< Gfx_SceneEntityEntry >                    myEntities;
    std::vector< Gfx_SceneCameraEntry >                    myCameras;
    Gfx_SceneObjectiveDesc                                 myObjective;
};

// Stable string-id → dense table index maps (array order in scene JSON).
struct Gfx_SceneIdTables {
    std::unordered_map< std::string, uint32_t > myMeshIdByName;
    std::unordered_map< std::string, uint32_t > myTextureIdByName;
    std::unordered_map< std::string, uint32_t > myMaterialIdByName;
    std::unordered_map< std::string, uint32_t > myLogicalMeshIdByName;
};

Gfx_SceneIdTables Gfx_BuildSceneIdTables( const Gfx_SceneDesc& aScene );
