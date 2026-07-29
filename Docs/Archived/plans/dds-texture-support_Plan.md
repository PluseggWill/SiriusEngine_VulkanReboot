# Plan: dds-texture-support

**Status:** Closed (2026-07-29)  
**Parent:** Bistro / rich-scene import (post S10) · user request 2026-07-29  
**Progress:** [`dds-texture-support_Progress.md`](dds-texture-support_Progress.md) *(archived together)*

## Goal

Runtime loads `.dds` scene textures as **GPU BC blocks** (no CPU decompress), and MeshImport can **preserve / resize** BC DDS when baking glTF packs (Bistro).

## Problem

- `Util_ImageDecode` / `Vk_TextureLoader` only decode via stb → RGBA8 + blit mipgen.
- ORCA/FBX2glTF Bistro textures are DDS (`DXT1` albedo, `ATI2` normals, full mip chains).
- MeshImport falls back to raw copy when stb fails; `--tex-max` cannot downscale BC.

## Non-goals

- Cubemap / volume DDS
- ASTC / ETC / Basis / KTX2
- Multi-slot materials (normal maps wired through shaders) — load-path only; sRGB vs linear via path heuristic
- Committing ORCA textures or `.tools/` binaries to git
- Changing CI smoke scene to Bistro

## Approach

1. **Parse DDS on CPU** (`Util_DdsDecode`): legacy FourCC + DX10 header → contiguous mip payload + Vulkan-mappable BC format.
2. **Upload BC** in `Vk_TextureLoader`: create image with BC VkFormat, copy **all mips** from staging (no `GenerateMipmaps` on compressed).
3. **Device:** require `textureCompressionBC` at device create / suitability.
4. **MeshImport:** if source is DDS and resize needed → shell `texconv` (`.tools/DirectXTex/texconv.exe` or `TEXCONV` env); else copy DDS; keep `.dds` in scene fragment paths.

## Full BC matrix (v0 must map)

| Family | Legacy FourCC / DX10 DXGI | VkFormat (UNORM / SRGB / SNORM / FLOAT) |
|--------|---------------------------|----------------------------------------|
| BC1 | DXT1 | `BC1_RGB_*_BLOCK` |
| BC2 | DXT2/DXT3 | `BC2_*_BLOCK` |
| BC3 | DXT4/DXT5 | `BC3_*_BLOCK` |
| BC4 | ATI1 / BC4U / BC4S | `BC4_*_BLOCK` |
| BC5 | ATI2 / BC5U / BC5S | `BC5_*_BLOCK` |
| BC6H | DX10 only | `BC6H_UFLOAT` / `SFLOAT` |
| BC7 | DX10 only | `BC7_*_BLOCK` |

sRGB: color formats (BC1/2/3/7) default **sRGB** unless path suggests linear (`Normal`, `ORM`, `Metal`, `Rough`, `AO`, `Mask`, …). BC4/5/6H stay linear.

## Touch list

| Area | Files |
|------|--------|
| Decode | `Util/Util_DdsDecode.{h,cpp}`, extend `Util_ImageDecode` or parallel GPU-image API |
| Upload | `Vk_TextureLoader.*`, `Vk_ResourceContext` multi-mip `CopyBufferToImage` |
| Device | `Vk_Renderer` features + `IsDeviceSuitable` |
| MeshImport | `Tools/MeshImport/main.cpp` (+ optional small helper); document texconv in `Docs/CLI.md` |
| Proj | `VulkanDesktop.vcxproj` / `.filters` |
| Docs | this Plan + Progress; `Docs/README.md` Active now |

## Ordered steps

1. Plan + Progress kickoff; README Active now
2. `Util_DdsDecode` + unit-style self-check (optional GfxTests) for DXT1/ATI2 headers
3. ResourceContext: copy buffer → image **per mip** (extent + buffer offsets)
4. `Vk_TextureLoader::LoadTexture` branch on `.dds` → BC upload; keep PNG path
5. Enable + require `textureCompressionBC`
6. MeshImport: DDS copy / texconv resize; fail clearly if texconv missing when resize needed
7. `Verify-CI` + `Verify-Smoke`; manual note for Bistro DDS load

## Verification

- **Verify-CI:** `powershell -File Scripts/Verify-CI.ps1`
- **Verify-Smoke:** `powershell -File Scripts/Verify-Smoke.ps1` (existing PNG scenes)
- **G0-validation:** N/A for CI scenes (no new pass/barrier topology); BC path exercised when Bistro available
- Manual: scene texture path ending `.dds` → `LoadSceneResources` success; log shows BC format + mip count

## Risks

| Risk | Mitigation |
|------|------------|
| GPU without BC | Fail device create with clear log (desktop target assumes BC) |
| DX10 TYPELESS | Treat as UNORM (match texconv `-tu`) |
| texconv not in `.tools/` | Document bootstrap; MeshImport errors with install hint |
| Pitch / mip size bugs | Validate byte counts vs DDS header; validation layer on dogfood |
