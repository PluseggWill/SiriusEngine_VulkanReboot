# Progress: dds-texture-support

**Plan:** [`dds-texture-support_Plan.md`](dds-texture-support_Plan.md)

## Closeout — 2026-07-29
- **Outcome:** Runtime BC DDS load (BC1–BC7, legacy FourCC + DX10) via `Util_DdsDecode` + `Vk_TextureLoader`; device requires `textureCompressionBC`. MeshImport copies DDS or resizes with texconv (`--texconv` / `TEXCONV` / `.tools/DirectXTex/texconv.exe`). Synced bindless generated artifacts to `kMaxBindlessTextures=256` (Bistro albedo set).
- **Verification:** `powershell -File Scripts/Verify-CI.ps1` exit 0; `powershell -File Scripts/Verify-Smoke.ps1` exit 0; Bistro combined smoke with 202× DDS albedos exit 0.
- **Deviations:** none (cubemap DDS still non-goal; BC1 always maps to RGB block formats — 1-bit alpha DDS still a known gap).
