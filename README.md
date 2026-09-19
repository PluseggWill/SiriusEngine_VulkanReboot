# VulkanDesktop

Vulkan learning / engine reboot sandbox (SiriusEngine).

第一次阅读渲染底层：先看 [Vulkan / RHI 新手导读](Docs/VulkanRhiGuide.md)，再看完整的 [Engine Architecture](Docs/EngineArchitecture.md)。

## New machine (Windows)

First-time setup: install **Visual Studio 2022** (Desktop C++ / v143), clone the repo, run **`setup.ps1`** (or `setup.cmd`) to fetch tools + Sponza blobs, build **Debug|x64**, then verify.

| Resource | Purpose |
|----------|---------|
| [`setup.ps1`](setup.ps1) / [`setup.cmd`](setup.cmd) | Download `.tools` (FBX2glTF, texconv) + Sponza MeshImport blobs; optional Bistro via `-BistroSourceZip` |
| [`Docs/bootstrap.md`](Docs/bootstrap.md) | Toolchain versions, repo layout, build/run, logs, troubleshooting |
| [`Scripts/Verify-Bootstrap.ps1`](Scripts/Verify-Bootstrap.ps1) | Automated: MSBuild → `--help` → short run → check `Logs/engine_runtime_log.txt` |

```powershell
powershell -ExecutionPolicy Bypass -File .\setup.ps1
# Optional rich scene (after downloading ORCA zip from NVIDIA):
# powershell -ExecutionPolicy Bypass -File .\setup.ps1 -BistroSourceZip D:\Downloads\Bistro_v5_2.zip
powershell -ExecutionPolicy Bypass -File Scripts/Verify-Bootstrap.ps1
```

Vendored **Vulkan 1.2.182** + **GLFW 3.3.4** under `lib/VulkanSDK/` (no system SDK required to compile). Optional system Vulkan SDK for `vulkaninfo` / validation layers: [`Docs/validation-layers.md`](Docs/validation-layers.md).

## Run (Windows)

Build `VulkanDesktop.sln` (Debug|x64), run `x64\Debug\VulkanDesktop.exe`.

**Asset root:** relative paths (`Data/…`, `VulkanDesktop/Shader_Generated/…`) resolve under the repository root. Default: auto-detect via `VulkanDesktop.sln` walk from cwd. Override in `Config/engine.json` (`"assetRoot"`) or CLI `--asset-root <dir>`. Optional `--config <file>`.

**Scene & startup:** Default scene `Data/Scenes/sponza.json` (`--scene <path>` to override; Stage 1 golden uses `demo.json`). Before Vulkan init, the app parses the scene and verifies all referenced assets exist (`[STARTUP]`). **Scene JSON authoring:** [`Docs/SceneJSON.md`](Docs/SceneJSON.md). Lifecycle/handoff: [`Docs/Archived/plans/scene-load_Plan.md`](Docs/Archived/plans/scene-load_Plan.md).

**Validation layers:** Khronos validation (`VK_LAYER_KHRONOS_validation`) is on in Debug builds by default, off in Release. Override with `Config/engine.json` (`enableValidationLayers`) or `--validation` / `--no-validation`. Layer messages go to `Logs/engine_runtime_log.txt` as `[VULKAN-VALIDATION]` when the debug utils messenger is active. Install and troubleshooting: [`Docs/validation-layers.md`](Docs/validation-layers.md).

## Shaders (GLSL → SPIR-V)

Sources under `VulkanDesktop/Shader/` → SPIR-V in `Shader_Generated/` via vendored **glslc** (VS Custom Build / `CompileShader.bat`). Details: [`Docs/bootstrap.md`](Docs/bootstrap.md). Logs: `Logs/engine_runtime_log.txt`, `Logs/shader_compile_log.txt`.

## Debug camera

| Input | Action |
|-------|--------|
| W / S / A / D | Move on horizontal plane (view-relative) |
| Q / E | Down / up (world Z) |
| Hold **RMB** + mouse | Look around |
| ImGui **Camera** panel | Move speed, mouse sensitivity |

Details: `Docs/Archived/plans/fps-camera_Plan.md`. Roadmap: `Docs/Active-Plan.md`. Architecture: `Docs/EngineArchitecture.md` §3.1.

## Renderer verification

Verified features and remaining work: [RendererStatus.md](Docs/RendererStatus.md).
Run `powershell -File Scripts/Verify-RendererQuality.ps1` after building for validation-enabled
cutout-shadow, CSM, material-path, GPU-cull and TAA/Bloom image regressions.
Use `--capture Logs/frame.png --capture-frame 60 --smoke-frames 62` to save a PNG without UI.
An optional `--tuning-file <json>` isolates captures from personal tuning.

Bistro resources and actual feature/performance results: [Bistro audit](Docs/BistroAudit-2026-09-16.md).
With locally imported assets, run `powershell -File Scripts/Verify-Bistro.ps1 -Mode Capture`
or `-Mode Perf -Width 1920 -Height 1080`. Captures use validation; performance runs use Release
  without validation or capture stalls. Current fixes and DDGI acceptance limits: [Bistro completion](Docs/BistroCompletion-2026-09-18.md).
