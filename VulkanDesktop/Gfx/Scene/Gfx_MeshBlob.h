#pragma once

#include "Gfx_MeshCpu.h"

#include <cstdint>
#include <string>

// Module: Gfx_MeshBlob — offline MeshImport `.smesh` blob (S10 / G3).
// On-disk: little-endian header + raw Gfx_Vertex[] + uint32 indices (MSVC x64 layout).
// Content hash covers vertex+index payload bytes; hosts must match Gfx_Vertex layout.

inline constexpr uint32_t kGfxMeshBlobMagic   = 0x48534D53u;  // 'SMSH' LE
inline constexpr uint32_t kGfxMeshBlobVersion = 1u;

struct Gfx_MeshBlobHeader {
    uint32_t myMagic       = kGfxMeshBlobMagic;
    uint32_t myVersion     = kGfxMeshBlobVersion;
    uint32_t myFlags       = 0;
    uint32_t myVertexCount = 0;
    uint32_t myIndexCount  = 0;
    float    myBoundsMin[ 3 ]{ 0.f, 0.f, 0.f };
    float    myBoundsMax[ 3 ]{ 0.f, 0.f, 0.f };
    uint64_t myContentHash = 0;  // FNV-1a of vertex+index payload
    uint32_t myReserved[ 2 ]{ 0, 0 };
};

struct Gfx_MeshBlobMeta {
    uint64_t myContentHash = 0;
    float    myBoundsMin[ 3 ]{ 0.f, 0.f, 0.f };
    float    myBoundsMax[ 3 ]{ 0.f, 0.f, 0.f };
    uint32_t myVertexCount = 0;
    uint32_t myIndexCount  = 0;
};

// FNV-1a 64 over raw payload bytes (stable when Gfx_Vertex layout matches across writer/reader).
uint64_t Gfx_MeshBlobFnv1a64( const void* aData, size_t aByteCount );

bool Gfx_MeshBlobIsSmeshPath( const std::string& aPath );

// Load blob into CPU mesh. Throws std::runtime_error on format / hash mismatch.
void Gfx_MeshBlobLoad( const std::string& aResolvedPath, Gfx_MeshCpu& aOut );

// Write blob + sidecar `<path>.meta.json` (hash/bounds/counts) for Util_VerifyManifest.
void Gfx_MeshBlobSave( const std::string& aResolvedPath, const Gfx_MeshCpu& aMesh );

// Read sidecar next to `.smesh` (path.smesh.meta.json). Returns false if missing.
bool Gfx_MeshBlobReadMeta( const std::string& aResolvedSmeshPath, Gfx_MeshBlobMeta& aOut );

// Verify header hash/bounds against sidecar meta (required) and recomputed payload hash.
void Gfx_MeshBlobVerifyFile( const std::string& aResolvedSmeshPath );
