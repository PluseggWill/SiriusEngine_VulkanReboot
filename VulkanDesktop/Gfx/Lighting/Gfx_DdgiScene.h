#pragma once
#include "../../RenderContract/Gpu_Ddgi.h"
#include "../Scene/Gfx_MeshCpu.h"
#include <vector>

// World-space geometry, independent of visibility/camera/raster LOD. BLEND is
// excluded by the caller until refractive ray transport is implemented.
class Gfx_DdgiScene {
public:
    void                            AddMesh( const Gfx_MeshCpu& aMesh, const glm::mat4& aTransform, uint32_t aMaterial );
    void                            Build();
    bool                            Trace( const glm::vec3& aOrigin, const glm::vec3& aDirection, float aMaxDistance, float& aDistance, uint32_t& aMaterial ) const;
    std::vector< Gpu_DdgiTriangle > myTriangles;
    std::vector< uint32_t >         myMaterialIds;
    std::vector< Gpu_DdgiNode >     myNodes;
};
