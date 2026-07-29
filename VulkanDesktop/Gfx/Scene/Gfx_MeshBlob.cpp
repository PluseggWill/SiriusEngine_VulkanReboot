#include "Gfx_MeshBlob.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime  = 1099511628211ull;

std::string MetaPathFor( const std::string& aSmeshPath ) {
    return aSmeshPath + ".meta.json";
}

void WriteBytes( std::ofstream& aOut, const void* aData, size_t aCount ) {
    aOut.write( reinterpret_cast< const char* >( aData ), static_cast< std::streamsize >( aCount ) );
    if ( !aOut ) {
        throw std::runtime_error( "Gfx_MeshBlob: write failed" );
    }
}

void ReadBytes( std::ifstream& aIn, void* aData, size_t aCount ) {
    aIn.read( reinterpret_cast< char* >( aData ), static_cast< std::streamsize >( aCount ) );
    if ( !aIn || static_cast< size_t >( aIn.gcount() ) != aCount ) {
        throw std::runtime_error( "Gfx_MeshBlob: unexpected EOF" );
    }
}

}  // namespace

uint64_t Gfx_MeshBlobFnv1a64( const void* aData, size_t aByteCount ) {
    const auto* bytes = static_cast< const uint8_t* >( aData );
    uint64_t    hash  = kFnvOffset;
    for ( size_t i = 0; i < aByteCount; ++i ) {
        hash ^= static_cast< uint64_t >( bytes[ i ] );
        hash *= kFnvPrime;
    }
    return hash;
}

bool Gfx_MeshBlobIsSmeshPath( const std::string& aPath ) {
    if ( aPath.size() < 6 ) {
        return false;
    }
    const size_t dot = aPath.find_last_of( '.' );
    if ( dot == std::string::npos ) {
        return false;
    }
    std::string ext = aPath.substr( dot );
    for ( char& c : ext ) {
        if ( c >= 'A' && c <= 'Z' ) {
            c = static_cast< char >( c - 'A' + 'a' );
        }
    }
    return ext == ".smesh";
}

void Gfx_MeshBlobLoad( const std::string& aResolvedPath, Gfx_MeshCpu& aOut ) {
    std::ifstream in( aResolvedPath, std::ios::binary );
    if ( !in ) {
        throw std::runtime_error( "Gfx_MeshBlob: failed to open " + aResolvedPath );
    }

    Gfx_MeshBlobHeader header{};
    ReadBytes( in, &header, sizeof( header ) );
    if ( header.myMagic != kGfxMeshBlobMagic ) {
        throw std::runtime_error( "Gfx_MeshBlob: bad magic in " + aResolvedPath );
    }
    if ( header.myVersion != kGfxMeshBlobVersion ) {
        throw std::runtime_error( "Gfx_MeshBlob: unsupported version in " + aResolvedPath );
    }
    if ( header.myVertexCount == 0 || header.myIndexCount == 0 ) {
        throw std::runtime_error( "Gfx_MeshBlob: empty mesh in " + aResolvedPath );
    }

    aOut.myVertices.resize( header.myVertexCount );
    aOut.myIndices.resize( header.myIndexCount );
    ReadBytes( in, aOut.myVertices.data(), sizeof( Gfx_Vertex ) * header.myVertexCount );
    ReadBytes( in, aOut.myIndices.data(), sizeof( uint32_t ) * header.myIndexCount );

    const size_t           vertBytes = sizeof( Gfx_Vertex ) * header.myVertexCount;
    const size_t           idxBytes  = sizeof( uint32_t ) * header.myIndexCount;
    std::vector< uint8_t > payload( vertBytes + idxBytes );
    std::memcpy( payload.data(), aOut.myVertices.data(), vertBytes );
    std::memcpy( payload.data() + vertBytes, aOut.myIndices.data(), idxBytes );
    const uint64_t computed = Gfx_MeshBlobFnv1a64( payload.data(), payload.size() );
    if ( computed != header.myContentHash ) {
        throw std::runtime_error( "Gfx_MeshBlob: content hash mismatch in " + aResolvedPath );
    }

    aOut.myLocalBounds.myMin = { header.myBoundsMin[ 0 ], header.myBoundsMin[ 1 ], header.myBoundsMin[ 2 ] };
    aOut.myLocalBounds.myMax = { header.myBoundsMax[ 0 ], header.myBoundsMax[ 1 ], header.myBoundsMax[ 2 ] };
}

void Gfx_MeshBlobSave( const std::string& aResolvedPath, const Gfx_MeshCpu& aMesh ) {
    if ( aMesh.myVertices.empty() || aMesh.myIndices.empty() ) {
        throw std::runtime_error( "Gfx_MeshBlob: cannot save empty mesh" );
    }

    const size_t           vertBytes = sizeof( Gfx_Vertex ) * aMesh.myVertices.size();
    const size_t           idxBytes  = sizeof( uint32_t ) * aMesh.myIndices.size();
    std::vector< uint8_t > payload( vertBytes + idxBytes );
    std::memcpy( payload.data(), aMesh.myVertices.data(), vertBytes );
    std::memcpy( payload.data() + vertBytes, aMesh.myIndices.data(), idxBytes );
    const uint64_t hash = Gfx_MeshBlobFnv1a64( payload.data(), payload.size() );

    Gfx_MeshBlobHeader header{};
    header.myVertexCount    = static_cast< uint32_t >( aMesh.myVertices.size() );
    header.myIndexCount     = static_cast< uint32_t >( aMesh.myIndices.size() );
    header.myBoundsMin[ 0 ] = aMesh.myLocalBounds.myMin.x;
    header.myBoundsMin[ 1 ] = aMesh.myLocalBounds.myMin.y;
    header.myBoundsMin[ 2 ] = aMesh.myLocalBounds.myMin.z;
    header.myBoundsMax[ 0 ] = aMesh.myLocalBounds.myMax.x;
    header.myBoundsMax[ 1 ] = aMesh.myLocalBounds.myMax.y;
    header.myBoundsMax[ 2 ] = aMesh.myLocalBounds.myMax.z;
    header.myContentHash    = hash;

    {
        std::ofstream out( aResolvedPath, std::ios::binary | std::ios::trunc );
        if ( !out ) {
            throw std::runtime_error( "Gfx_MeshBlob: failed to create " + aResolvedPath );
        }
        WriteBytes( out, &header, sizeof( header ) );
        WriteBytes( out, aMesh.myVertices.data(), vertBytes );
        WriteBytes( out, aMesh.myIndices.data(), idxBytes );
    }

    nlohmann::json meta;
    meta[ "contentHash" ] = hash;
    meta[ "boundsMin" ]   = nlohmann::json::array( { header.myBoundsMin[ 0 ], header.myBoundsMin[ 1 ], header.myBoundsMin[ 2 ] } );
    meta[ "boundsMax" ]   = nlohmann::json::array( { header.myBoundsMax[ 0 ], header.myBoundsMax[ 1 ], header.myBoundsMax[ 2 ] } );
    meta[ "vertexCount" ] = header.myVertexCount;
    meta[ "indexCount" ]  = header.myIndexCount;

    const std::string metaPath = MetaPathFor( aResolvedPath );
    std::ofstream     metaOut( metaPath, std::ios::trunc );
    if ( !metaOut ) {
        throw std::runtime_error( "Gfx_MeshBlob: failed to create " + metaPath );
    }
    metaOut << meta.dump( 2 );
}

bool Gfx_MeshBlobReadMeta( const std::string& aResolvedSmeshPath, Gfx_MeshBlobMeta& aOut ) {
    const std::string metaPath = MetaPathFor( aResolvedSmeshPath );
    std::ifstream     in( metaPath );
    if ( !in ) {
        return false;
    }
    nlohmann::json root;
    in >> root;
    aOut.myContentHash = root.at( "contentHash" ).get< uint64_t >();
    aOut.myVertexCount = root.at( "vertexCount" ).get< uint32_t >();
    aOut.myIndexCount  = root.at( "indexCount" ).get< uint32_t >();
    const auto& bmin   = root.at( "boundsMin" );
    const auto& bmax   = root.at( "boundsMax" );
    for ( int i = 0; i < 3; ++i ) {
        aOut.myBoundsMin[ i ] = bmin.at( i ).get< float >();
        aOut.myBoundsMax[ i ] = bmax.at( i ).get< float >();
    }
    return true;
}

void Gfx_MeshBlobVerifyFile( const std::string& aResolvedSmeshPath ) {
    Gfx_MeshCpu mesh;
    Gfx_MeshBlobLoad( aResolvedSmeshPath, mesh );

    Gfx_MeshBlobMeta meta{};
    if ( !Gfx_MeshBlobReadMeta( aResolvedSmeshPath, meta ) ) {
        throw std::runtime_error( "Gfx_MeshBlob: missing sidecar meta for " + aResolvedSmeshPath );
    }
    if ( meta.myVertexCount != mesh.myVertices.size() || meta.myIndexCount != mesh.myIndices.size() ) {
        throw std::runtime_error( "Gfx_MeshBlob: meta counts mismatch for " + aResolvedSmeshPath );
    }
    const float eps = 1e-4f;
    const float vmin[ 3 ]{ mesh.myLocalBounds.myMin.x, mesh.myLocalBounds.myMin.y, mesh.myLocalBounds.myMin.z };
    const float vmax[ 3 ]{ mesh.myLocalBounds.myMax.x, mesh.myLocalBounds.myMax.y, mesh.myLocalBounds.myMax.z };
    for ( int i = 0; i < 3; ++i ) {
        if ( std::fabs( meta.myBoundsMin[ i ] - vmin[ i ] ) > eps || std::fabs( meta.myBoundsMax[ i ] - vmax[ i ] ) > eps ) {
            throw std::runtime_error( "Gfx_MeshBlob: meta bounds mismatch for " + aResolvedSmeshPath );
        }
    }

    const size_t           vertBytes = sizeof( Gfx_Vertex ) * mesh.myVertices.size();
    const size_t           idxBytes  = sizeof( uint32_t ) * mesh.myIndices.size();
    std::vector< uint8_t > payload( vertBytes + idxBytes );
    std::memcpy( payload.data(), mesh.myVertices.data(), vertBytes );
    std::memcpy( payload.data() + vertBytes, mesh.myIndices.data(), idxBytes );
    const uint64_t computed = Gfx_MeshBlobFnv1a64( payload.data(), payload.size() );
    if ( computed != meta.myContentHash ) {
        throw std::runtime_error( "Gfx_MeshBlob: meta hash mismatch for " + aResolvedSmeshPath );
    }
}
