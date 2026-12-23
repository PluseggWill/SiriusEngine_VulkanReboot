#include "Gfx_DdgiScene.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/packing.hpp>
#include <numeric>
#include <stdexcept>

namespace {

constexpr uint32_t kLeafCapacity   = 8;
constexpr uint32_t kLeafCountShift = 28;
constexpr uint32_t kLeafIndexMask  = 0x0fffffffu;
constexpr float    kBoundsPadding  = 1e-5f;

struct TriangleBounds {
    glm::vec3 myMinimum;
    glm::vec3 myMaximum;
    glm::vec3 myCentroid;
};

// Build a preorder tree. Each node stores the first index AFTER its subtree,
// allowing both the CPU reference tracer and GPU tracer to walk without a stack.
class BvhBuilder {
public:
    explicit BvhBuilder( Gfx_DdgiScene& aScene ) : myScene( aScene ), myOrder( aScene.myTriangles.size() ) {
        std::iota( myOrder.begin(), myOrder.end(), 0u );
        myBounds.reserve( myOrder.size() );

        for ( const auto& triangle : aScene.myTriangles ) {
            const glm::vec3 position = triangle.myPosition;
            const glm::vec3 vertex1  = position + glm::vec3( triangle.myEdge1 );
            const glm::vec3 vertex2  = position + glm::vec3( triangle.myEdge2 );
            const glm::vec3 minimum  = glm::min( position, glm::min( vertex1, vertex2 ) );
            const glm::vec3 maximum  = glm::max( position, glm::max( vertex1, vertex2 ) );
            myBounds.push_back( { minimum, maximum, ( minimum + maximum ) * 0.5f } );
        }
    }

    void Build() {
        BuildSubtree( 0, static_cast< uint32_t >( myOrder.size() ) );
        ReorderTriangles();
    }

private:
    void BuildSubtree( uint32_t aBegin, uint32_t aEnd ) {
        glm::vec3 minimum( 1e30f ), maximum( -1e30f );
        glm::vec3 centroidMinimum( 1e30f ), centroidMaximum( -1e30f );

        for ( uint32_t ordinal = aBegin; ordinal < aEnd; ++ordinal ) {
            const auto& bounds = myBounds[ myOrder[ ordinal ] ];
            minimum            = glm::min( minimum, bounds.myMinimum );
            maximum            = glm::max( maximum, bounds.myMaximum );
            centroidMinimum    = glm::min( centroidMinimum, bounds.myCentroid );
            centroidMaximum    = glm::max( centroidMaximum, bounds.myCentroid );
        }

        const uint32_t nodeIndex = static_cast< uint32_t >( myScene.myNodes.size() );
        myScene.myNodes.push_back( { glm::vec4( minimum - kBoundsPadding, 0 ), glm::vec4( maximum + kBoundsPadding, 0 ) } );

        const uint32_t triangleCount = aEnd - aBegin;
        if ( triangleCount <= kLeafCapacity ) {
            // The upper four bits encode leaf count; the lower 28 encode its
            // first triangle in the reordered array. Zero count denotes a branch.
            myScene.myNodes[ nodeIndex ].myMin.w = glm::uintBitsToFloat( ( triangleCount << kLeafCountShift ) | aBegin );
        }
        else {
            const glm::vec3 span      = centroidMaximum - centroidMinimum;
            int             splitAxis = span.y > span.x ? 1 : 0;
            if ( span.z > span[ splitAxis ] ) {
                splitAxis = 2;
            }

            const uint32_t midpoint = aBegin + triangleCount / 2;
            std::nth_element( myOrder.begin() + aBegin, myOrder.begin() + midpoint, myOrder.begin() + aEnd,
                              [ & ]( uint32_t aLeft, uint32_t aRight ) { return myBounds[ aLeft ].myCentroid[ splitAxis ] < myBounds[ aRight ].myCentroid[ splitAxis ]; } );

            BuildSubtree( aBegin, midpoint );
            BuildSubtree( midpoint, aEnd );
        }

        myScene.myNodes[ nodeIndex ].myMax.w = glm::uintBitsToFloat( static_cast< uint32_t >( myScene.myNodes.size() ) );
    }

    void ReorderTriangles() {
        std::vector< Gpu_DdgiTriangle > triangles;
        std::vector< uint32_t >         materials;
        triangles.reserve( myOrder.size() );
        materials.reserve( myOrder.size() );

        for ( uint32_t sourceIndex : myOrder ) {
            triangles.push_back( myScene.myTriangles[ sourceIndex ] );
            materials.push_back( myScene.myMaterialIds[ sourceIndex ] );
        }

        myScene.myTriangles   = std::move( triangles );
        myScene.myMaterialIds = std::move( materials );
    }

    Gfx_DdgiScene&                myScene;
    std::vector< uint32_t >       myOrder;
    std::vector< TriangleBounds > myBounds;
};

bool IntersectsBounds( const Gpu_DdgiNode& aNode, const glm::vec3& aOrigin, const glm::vec3& aDirection, float aMaximumDistance ) {
    float nearDistance = 0;
    float farDistance  = aMaximumDistance;

    for ( int axis = 0; axis < 3; ++axis ) {
        // Avoid infinities/NaNs for parallel rays exactly on a slab boundary.
        if ( std::abs( aDirection[ axis ] ) < 1e-10f ) {
            if ( aOrigin[ axis ] < aNode.myMin[ axis ] || aOrigin[ axis ] > aNode.myMax[ axis ] ) {
                return false;
            }
            continue;
        }

        const float entry = ( aNode.myMin[ axis ] - aOrigin[ axis ] ) / aDirection[ axis ];
        const float exit  = ( aNode.myMax[ axis ] - aOrigin[ axis ] ) / aDirection[ axis ];
        nearDistance      = std::max( nearDistance, std::min( entry, exit ) );
        farDistance       = std::min( farDistance, std::max( entry, exit ) );
    }

    return nearDistance <= farDistance;
}

bool IntersectsTriangle( const Gpu_DdgiTriangle& aTriangle, const glm::vec3& aOrigin, const glm::vec3& aDirection, float& aClosestDistance ) {
    const glm::vec3 edge1          = aTriangle.myEdge1;
    const glm::vec3 edge2          = aTriangle.myEdge2;
    const glm::vec3 crossDirection = glm::cross( aDirection, edge2 );
    const float     determinant    = glm::dot( edge1, crossDirection );
    if ( std::abs( determinant ) < 1e-10f ) {
        return false;
    }

    const glm::vec3 offset       = aOrigin - glm::vec3( aTriangle.myPosition );
    const float     barycentricU = glm::dot( offset, crossDirection ) / determinant;
    if ( barycentricU < 0 || barycentricU > 1 ) {
        return false;
    }

    const glm::vec3 crossOffset  = glm::cross( offset, edge1 );
    const float     barycentricV = glm::dot( aDirection, crossOffset ) / determinant;
    const float     distance     = glm::dot( edge2, crossOffset ) / determinant;
    if ( barycentricV < 0 || barycentricU + barycentricV > 1 || distance <= 1e-4f || distance >= aClosestDistance ) {
        return false;
    }

    aClosestDistance = distance;
    return true;
}

}  // namespace

void Gfx_DdgiScene::AddMesh( const Gfx_MeshCpu& aMesh, const glm::mat4& aTransform, uint32_t aMaterial ) {
    const bool mirrored = glm::determinant( glm::mat3( aTransform ) ) < 0;

    for ( size_t firstIndex = 0; firstIndex + 2 < aMesh.myIndices.size(); firstIndex += 3 ) {
        // Mirroring flips winding; preserve the outward normal used for probe
        // classification, even under a negative/nonuniform entity scale.
        const auto&     vertex0  = aMesh.myVertices.at( aMesh.myIndices[ firstIndex ] );
        const auto&     vertex1  = aMesh.myVertices.at( aMesh.myIndices[ firstIndex + ( mirrored ? 2 : 1 ) ] );
        const auto&     vertex2  = aMesh.myVertices.at( aMesh.myIndices[ firstIndex + ( mirrored ? 1 : 2 ) ] );
        const glm::vec3 position = glm::vec3( aTransform * glm::vec4( vertex0.pos, 1 ) );
        const glm::vec3 edge1    = glm::vec3( aTransform * glm::vec4( vertex1.pos, 1 ) ) - position;
        const glm::vec3 edge2    = glm::vec3( aTransform * glm::vec4( vertex2.pos, 1 ) ) - position;
        const glm::vec3 normal   = glm::cross( edge1, edge2 );
        if ( glm::dot( normal, normal ) < 1e-16f ) {
            continue;
        }

        // UVs occupy unused w components as bit-preserving packed half pairs.
        myTriangles.push_back( { glm::vec4( position, glm::uintBitsToFloat( glm::packHalf2x16( vertex0.texCoord ) ) ),
                                 glm::vec4( edge1, glm::uintBitsToFloat( glm::packHalf2x16( vertex1.texCoord ) ) ),
                                 glm::vec4( edge2, glm::uintBitsToFloat( glm::packHalf2x16( vertex2.texCoord ) ) ) } );
        myMaterialIds.push_back( aMaterial );
    }
}

void Gfx_DdgiScene::Build() {
    if ( myTriangles.size() > size_t( kDdgiTrianglePageSize ) * kDdgiTrianglePages ) {
        throw std::runtime_error( "DDGI software geometry exceeds four triangle pages (4,194,304 triangles)" );
    }

    myNodes.clear();
    if ( !myTriangles.empty() ) {
        BvhBuilder( *this ).Build();
    }
}

bool Gfx_DdgiScene::Trace( const glm::vec3& aOrigin, const glm::vec3& aDirection, float aMaxDistance, float& aDistance, uint32_t& aMaterial ) const {
    bool hit           = false;
    aDistance          = aMaxDistance;
    uint32_t nodeIndex = 0;

    while ( nodeIndex < myNodes.size() ) {
        const auto&    node        = myNodes[ nodeIndex ];
        const uint32_t escapeIndex = glm::floatBitsToUint( node.myMax.w );
        if ( !IntersectsBounds( node, aOrigin, aDirection, aDistance ) ) {
            nodeIndex = escapeIndex;
            continue;
        }

        const uint32_t packedLeaf    = glm::floatBitsToUint( node.myMin.w );
        const uint32_t triangleCount = packedLeaf >> kLeafCountShift;
        if ( triangleCount == 0 ) {
            ++nodeIndex;
            continue;
        }

        const uint32_t firstTriangle = packedLeaf & kLeafIndexMask;
        for ( uint32_t triangle = firstTriangle; triangle < firstTriangle + triangleCount; ++triangle ) {
            if ( IntersectsTriangle( myTriangles[ triangle ], aOrigin, aDirection, aDistance ) ) {
                aMaterial = myMaterialIds[ triangle ];
                hit       = true;
            }
        }

        nodeIndex = escapeIndex;
    }

    return hit;
}
