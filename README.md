# VulkanDesktop (SiriusEngine)

Real-time Vulkan 1.4 rendering engine (Windows x64 / C++20 / VMA) featuring ForwardLit and HybridDeferred pipelines, Bindless + Batch material paths, Cascaded Shadow Maps, Split-Sum IBL, SSAO/HBAO+/GTAO, SSR, software ray-traced world-space DDGI, TAA, and Bloom.

- Rendering audit, bug inventory & modernization roadmap: [`Docs/ModernEngineRoadmap.md`](Docs/ModernEngineRoadmap.md)
- Vulkan / RHI onboarding guide: [`Docs/VulkanRhiGuide.md`](Docs/VulkanRhiGuide.md)
- Layer boundaries & locked invariants: [`Docs/EngineArchitecture.md`](Docs/EngineArchitecture.md)

## Active Refactoring & Roadmap

### RHI v2 — Vulkan 1.4 Core Thin HAL

SiriusEngine targets **Vulkan 1.4 Core** directly (pinned SDK `1.4.350.0` in [`Config/vulkan-sdk-version.txt`](Config/vulkan-sdk-version.txt); no Vulkan 1.0–1.3 compatibility fallback paths in the new RHI) and is migrating to a unidirectional stack:

```text
Gfx/ -> RhiUtil/ -> Rhi/ <- Rhi/Vulkan/
```

Public `Rhi/`, `RhiUtil/`, and `Gfx/` headers stay free of `<vulkan/vulkan.h>`. Objects use move-only Fast-PImpl inline storage (`Rhi_OpaqueStorage`) for zero virtual dispatch, zero heap allocation, and zero hot-path hash-map lookups while legacy `RenderCore/Vk_*` bridges are retired phase by phase.

| Phase | Status | Scope |
|---|---|---|
| **Phase A** | Done | `Rhi_OpaqueStorage`, `Rhi_Instance`, `Rhi_Device`, `Rhi_Queue` (Graphics/Compute/Copy) + `Rhi_TimelineFence`, `Rhi_SwapChain`, `Rhi_QueryPool`, `RhiUtil_DeletionQueue`, `RhiUtil_GpuProfiler`, and `RhiTests_PhaseA` |
| **Phase B** | Planned | `Rhi_MemoryHeap` (Committed & Placed/Aliased VMA allocations), separated `Rhi_Buffer`/`Rhi_Texture` and typed `Rhi_BufferView`/`Rhi_TextureView`, `RhiUtil_UploadRing` & `RhiUtil_TransientPool`, persistent scene RHI handles |
| **Phase C** | Planned | Typed command lists (`Copy -> Compute -> Graphics`), semantic `Rhi_ResourceState` with batched `vkCmdPipelineBarrier2`, Dynamic Rendering (`BeginRendering`/`EndRendering`), `RhiUtil_FrameContext`, removal of `Vk_FgBarrierCompiler` |
| **Phase D** | Planned | Bindless-first binding (`Rhi_BindingLayout`, `Rhi_ResourceSet`, `Rhi_BindlessTable`, `RhiUtil_BindlessAllocator`) and format-driven pipelines with push-constant limit validation |
| **Phase E** | Planned | Full `Gfx/*` pass migration and removal of legacy `Vk_RhiBackend` / `Vk_RhiConversions` / `Vk_RhiDevice` / `*Adopt` bridges (`Vk_NativeBridge.h` retained only for ImGui & RenderDoc) |
| **Phase F** | Planned | Headless `RhiTests` contract suite enabling Render Graph transient aliasing, Async Compute, and GPU-driven MDI |

### Rendering Modernization (see [`Docs/ModernEngineRoadmap.md`](Docs/ModernEngineRoadmap.md))

- **Phase 0 (Correctness & Performance):** Vulkan ZO + Infinite Reverse-Z primary camera, hardware Early-Z + lean G-Buffer (drop `WorldPosition` RT and full-screen depth copy), per-object `prevModel` motion vectors, PBR/IBL/SSR energy & Hi-Z fixes, and push-constant UBO compliance.
- **Phase 1 (Modern GPU Foundation):** Declarative Render Graph with VMA transient aliasing, Async Compute overlap, mega VB/IB + conservative Hi-Z occlusion + `vkCmdDrawIndexedIndirectCount` (MDI), and frame-budgeted async asset streaming + multithreaded recording.
- **Phase 2 (Lighting, HDR & Materials):** Real logarithmic-Z Clustered / Forward+ multi-light with local shadow atlas, FP16/BC6H HDR IBL, histogram auto-exposure, multi-mip Bloom, AgX / PBR Neutral tonemapping, MikkTSpace tangents, and extended PBR materials.
- **Phase 3–4 (Next-Gen & Dynamic World):** Offline meshlets + `VK_EXT_mesh_shader` / Visibility Buffer, hardware ray tracing (`VK_KHR_acceleration_structure` + `VK_KHR_ray_query`) with spatiotemporal denoising, upscaling, volumetrics, and skeletal animation.

## Quick Start (Windows x64)

Requires **Visual Studio 2022** (Desktop development with C++ / `v143`) and a local **Vulkan SDK** pinned in [`Config/vulkan-sdk-version.txt`](Config/vulkan-sdk-version.txt) (installed/aligned automatically by `setup.ps1` or `Scripts/Ensure-VulkanSdk.ps1`). Third-party libraries (GLFW, GLM, VMA, ImGui, etc.) are vendored in-repo. See [`Docs/bootstrap.md`](Docs/bootstrap.md) and [`Docs/CLI.md`](Docs/CLI.md) for details.

```powershell
# 1. Optional: ensure pinned Vulkan SDK, offline tools, and default assets
#    (pass -BistroSourceZip <path> to also import NVIDIA ORCA Bistro)
powershell -ExecutionPolicy Bypass -File .\setup.ps1

# 2. Build and run G0 CI checks (clang-format + Shader I/O + MSBuild + SPIR-V drift + GfxTests)
powershell -File Scripts/Verify-CI.ps1

# 3. Launch the default scene (Data/Scenes/sponza.json)
.\x64\Debug\VulkanDesktop.exe --asset-root .
```

## Verification Suite

| Script | Coverage |
|---|---|
| `Scripts/Verify-CI.ps1` | `clang-format`, Shader I/O, MSBuild, SPIR-V drift, and `GfxTests.exe` |
| `Scripts/Verify-Smoke.ps1` | Runtime smoke on `Data/Scenes/sponza.json` for both CPU Indirect and `--gpu-cull` |
| `Scripts/Verify-RendererQuality.ps1` | Validation-enabled regression for MASK/Opaque shadows, CSM 1/2/4, Bindless vs. Batch parity, GPU Cull parity, TAA/Bloom, and exposure |
| `Scripts/Verify-Ddgi.ps1` | Sync Validation regression for DDGI emissive, color change, occlusion, sun bounce, staggered updates, and camera motion |

## Debug Camera

`W/S/A/D` horizontal move · `Q/E` vertical move · hold **Right Mouse Button** to look around. Validation layer setup is documented in [`Docs/validation-layers.md`](Docs/validation-layers.md).
