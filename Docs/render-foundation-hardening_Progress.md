# Progress — render-foundation-hardening

**Epic plan:** [`render-foundation-hardening_Plan.md`](render-foundation-hardening_Plan.md) (design reference; task details there)
**State:** WIP — Track A, FND-B1/B2, FND-C1–C3, FND-D1, and FND-E1–E4 closed; optional E5/B3 or close FND

---

## Track A — Robustness floor ✅ (2026-08-04)

### FND-A2 — Dead code purge ✅

Deleted (all grep-verified zero references beforehand):

- `Vk_GBufferPass.cpp` anonymous-namespace duplicates (~90 LoC): `DepthImageBarrier` / `ColorImageBarrier` / `BindHybridSceneDescriptors` / `CmdBarrierGBufferColorsForDeferredRead` / `CmdBarrierGBufferDepthForShaderRead` / `CmdBarrierShadowMapForDeferredRead` / `CmdCopyGBufferDepthToSwapchain` — live versions in `Vk_FgBarrierCompiler.cpp` / `Vk_FrameGraph.cpp`.
- `Vk_FgResourceRegistry.{h,cpp}` (unused FG resource id enum), `Vk_Window.{h,cpp}` (empty stub), `Vk_Texture.h` (0-byte) + vcxproj/filters entries.
- `Vk_SceneGpuContext::myRenderObjects` (never read/written) + stale `Vk_Types.h` include comment.
- `Gfx_PostProcessPass` legacy alias block (`ComputePassState` / `ComputePipelinesInitDesc` / `CreateComputePipelines` / `DestroyComputePipelines`); no external callers existed.

### FND-A1 — Rhi handle unification + strict validation ✅

**Backend (`Vk_RhiBackend.cpp`):**

- All `RhiVulkan::*Adopt` functions now take `const Rhi_Device&` and register **non-owned table records** (extends the old `TextureAdopt` pattern to pipeline / pipelineLayout / descriptorSet / setLayout / sampler / renderPass / framebuffer / buffer). Double-adopt returns distinct ids (documented, no dedupe).
- `DeviceImpl::myNonOwnedIds` (single id space → one set) marks adopted entries; all `DeviceDestroy*` and `DestroyOwnedResources` skip native `vkDestroy*`/`vmaDestroy*` for them and only erase the mapping.
- **All `reinterpret_cast` pointer-decode fallbacks deleted** — resolve is table-only: miss → `LogUnknownIdOnce` (one-shot `[RHI]` error, kind+id) + fail-closed null. Covers the 7 `Resolve*`, `ResolveVkBuffer`/`ResolveBufferVk`, buffer/image barrier lookup, `DeviceUpdateDescriptorImages/Buffers` (miss now **skips the write** instead of writing garbage) and `BufferGetVk`/`DescriptorSetLayoutGetVk`.
- New public API `Rhi::DeviceDestroyDescriptorSet` — erase-only handle drop (pool owns allocated sets; adopted sets external). Pool destroy still scrubs its allocated sets (adopted carry poolId 0).
- Five device-less `*GetVk` "adopt-only fallback" overloads removed from `Vk_RhiBackend.h`.

**Call-site migration (adopt → use → destroy symmetry):**

- `Vk_FrameGraph.cpp` — GBuffer/hybrid RP+FB per-frame adopts now destroyed after End; `gpu` structs hoisted so early-outs can't leak entries.
- `Vk_ShadowMapPass.cpp` — object-set-layout adopt destroyed right after `CreateResources` (creation-only use); per-frame mesh VB/IB + object descriptor set adopts destroyed after `Record`; frame-cmd bind moved before adopts (leak-proof early out).
- `Vk_PostProcessPass.cpp` — swapchain RP adopt destroyed after tonemap pipeline create; per-frame RP/FB adopts destroyed after `RecordTonemap`.
- `Vk_DeferredLightingPass.cpp` / `Vk_ShadowAoSoftPass.cpp` — IBL samplers + lighting-globals buffer adopts now destroyed after `UpdateDescriptors` (previously never released — fine with pointer encoding, table growth after A1).

**Tests:** `TestRhiStaleHandleFailsClosed` (new) — stale id resolves null, re-destroy no-op, foreign id fails closed, double-adopt distinct ids. `TestRhiGraphicsRecordingSurface` updated to device-based adopts + erase-only destroys.

**Verification:** `Verify-CI.ps1` ✅ (clang-format 280 files, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ both passes (CPU indirect + `--gpu-cull`), zero `[RHI]` errors in runtime log, clean shutdown.

**Incidental:** fixed pre-existing clang-format violation in `Tools/MeshImport/main.cpp` (cosmetic line-wrap only — was already failing `Assert-ClangFormat` at HEAD and blocking the CI gate).

---

## Track B — Rhi surface completion

### FND-B1 — Indirect + transfer command surface ✅ (2026-08-04)

**Public Rhi surface:**

- `Rhi_BufferUsage::Indirect` → `VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT`.
- `Rhi_Access::IndirectCommandRead` → `VK_ACCESS_INDIRECT_COMMAND_READ_BIT`.
- `Rhi_Access::VertexAttributeRead` → `VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT`.
- `Rhi::CommandListDrawIndexedIndirect` → `vkCmdDrawIndexedIndirect`.
- `Rhi::CommandListFillBuffer` → `vkCmdFillBuffer` (`mySizeBytes == 0` maps to `VK_WHOLE_SIZE`).
- `Rhi::CommandListCopyBuffer` → `vkCmdCopyBuffer` with a single `BufferCopy` region.
- `Rhi::CommandListClearAttachments` → `vkCmdClearAttachments` inside the active render pass, with color/depth clear descriptors and explicit clear rects.

**Backend behavior:**

- All new commands fail closed on missing command buffer, invalid/unknown handles, zero draw counts, or empty copy/clear ranges.
- Buffer resolution uses the FND-A1 table-only resolver, so stale/foreign ids log once and skip the command.
- Descriptor-image updates now also skip non-zero stale texture ids rather than writing null image views.

**Tests:** `TestRhiGraphicsRecordingSurface` now compiles and no-ops through the new draw-indirect, fill, copy, clear-attachments, indirect access, vertex-attribute access, and indirect-buffer-usage surfaces on a headless command list.

**Verification:** `MSBuild Debug|x64` ✅ · `GfxTests` ✅ · `Verify-CI.ps1` ✅ · `Verify-Smoke.ps1` ✅ · runtime log has no `[RHI]` unknown-handle errors.

### FND-B2 — Vertex-input description in Rhi ✅ (2026-08-05)

**Rhi surface:**

- Added `Rhi_VertexFormat` (`R32G32_Sfloat`, `R32G32B32_Sfloat`) and `GraphicsPipelineDesc::VertexInputDesc` with binding/attribute arrays.
- Removed `GraphicsPipelineDesc::myStandardGfxVertexInput`; pipeline creators now pass explicit vertex input data or leave it empty for fullscreen/no-vertex-input passes.
- `Vk_RhiBackend.cpp` now translates Rhi vertex input descriptions and no longer includes `../Gfx/Gfx_Vertex.h`.
- `myTopology` is now explicitly mapped through `ToVkPrimitiveTopology`; unsupported values fail closed with a RHI error log.

**Gfx side:**

- `Gfx_Vertex.h` owns `Gfx_MakeStandardVertexInputDesc()` as the single source of the engine vertex layout.
- `Gfx_ShadowMapPass` uses the helper when creating its graphics pipeline; other graphics passes already use no vertex input.

**Acceptance:**

- `rg "#include.*Gfx|myStandardGfxVertexInput" VulkanDesktop/RenderCore/Vk_RhiBackend.cpp` ✅ zero hits.
- Full smoke creates scene, shadow, hybrid, bindless, and GPU-cull paths successfully.

**Verification:** `Verify-CI.ps1` ✅ (clang-format, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ (default + `--gpu-cull`).

---

## Track C — Geometry path migration

### FND-C1 — GpuCull → Gfx/Rhi ✅ (2026-08-05)

**Gfx pass (`Gfx/Culling/Gfx_GpuCull.*`):**

- Added Rhi-backed GPU pass state beside the existing CPU parity helpers: pipeline/layout/set-layout/pool, per-frame descriptor sets, adopted per-frame entity/indirect/counter buffers.
- Added `CreatePipeline`, `CreateFrameResources`, `Destroy*`, `MakeGpuResources`, and `RecordDispatches` matching the existing Gfx pass pattern.
- `RecordDispatches` now emits the cull buffer barriers, counter reset (`CommandListFillBuffer`), push constants, dispatches, and final `IndirectCommandRead` barrier through Rhi only.

**Vk shell (`RenderCore/Vk_GpuCull.*`):**

- Shrunk to SPIR-V loading, native frame-buffer allocation/mapping, one-time Rhi buffer adoption, and Rhi command-list binding before delegating record to `Gfx_GpuCull`.
- Removed native descriptor-set layout/pool/set allocation and native compute pipeline ownership from `Vk_GpuCullState`; the state now embeds `Gfx_GpuCull::PassState`.
- Added explicit `Vk_GpuCull::Destroy` before `Rhi::DeviceDestroy(myGfxRhiDevice)` so adopted records and Rhi-owned pipeline objects are released before the backend wrapper is destroyed.
- Removed stale `Vk_FrameData::myGpuCullDescriptorSet` because descriptor sets are now Rhi-owned in the Gfx pass state.

**Acceptance:**

- `rg "vkCmd" VulkanDesktop/RenderCore/Vk_GpuCull.cpp` ✅ zero hits.
- GPU cull ON smoke logs `GPU cull compute pipeline created (Gfx)` and `GPU cull dispatch: views=1 slots=25`.
- CPU cull OFF path remains unchanged; runtime still reports CPU indirect path in default smoke.

**Verification:** `Verify-CI.ps1` ✅ (clang-format, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ (default + `--gpu-cull`).

### FND-C2 — Scene draw record → Gfx ✅ (2026-08-05)

**Gfx recorder (`Gfx/Gfx_SceneDrawRecord.*`):**

- Added a Rhi-only scene draw recorder that consumes `Gfx_FrameRenderPacket` / `Gfx_PassDrawPacket` plus plain mesh/material/pipeline/descriptor DTOs.
- Ported per-draw vertex/index binding, object dynamic descriptor binding, direct/indirect draw, bindless and batch material paths, viewport/scissor, debug labels, and PiP clear-attachments to Rhi calls.
- Emits draw stats back to RenderCore so perf counters remain stable.

**Vk shell (`RenderCore/Vk_ScenePasses.cpp`):**

- Shrunk draw recording to DTO construction and delegation; native `vkCmd*` remaining in `Vk_ScenePasses.cpp` is forward WSI render-pass begin/end only.
- Forward, GBuffer opaque, deferred transparent, and Hybrid PiP all route through `Gfx_SceneDrawRecord`.
- Current bridge uses scoped per-record Rhi adoption of existing RenderCore-owned mesh/material/pipeline/descriptor/indirect handles, released immediately after record. This preserves behavior while leaving steady-state adopt caching to FND-E5.
- Updated misleading CPU-indirect log wording in `Vk_GBufferPass.cpp` to avoid naming backend commands from the render logic path.

**Acceptance:**

- `rg "vkCmd" VulkanDesktop/RenderCore/Vk_ScenePasses.cpp` ✅ only forward render-pass begin/end remain.
- `Gfx_SceneDrawRecord.*` has no Vulkan API/type dependency.
- Bindless default smoke and `FORCE_MATERIAL_BATCH=1` batch smoke both pass.

**Verification:** `Verify-CI.ps1` ✅ (clang-format, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ (default + `--gpu-cull`) · `FORCE_MATERIAL_BATCH=1 Verify-Smoke.ps1 -SkipGpuCull -SmokeFrames 60 -SmokeSeconds 3` ✅.

### FND-C3 — GBuffer resources/pipelines → Gfx ✅ (2026-08-05)

**Gfx pass (`Gfx/Lighting/Gfx_GBufferPass.*`):**

- Added Rhi-owned GBuffer textures, render pass, framebuffer, batch pipeline, and bindless pipeline.
- GBuffer MRT attachment formats and clear/final layouts now live in Gfx/Rhi; standard vertex input uses `Gfx_MakeStandardVertexInputDesc()` from FND-B2.
- Recreate destroys/rebuilds Rhi resources and pipelines through `Gfx_GBufferPass::CreateOrRecreateResources` / `RecreatePipelines` / `Destroy`.

**Vk shell (`RenderCore/Vk_GBufferPass.*`):**

- Removed native `vkCreateRenderPass`, `vkCreateFramebuffer`, `vkCreateGraphicsPipelines`, image creation, image-view creation, and VMA-owned GBuffer attachment teardown from `Vk_GBufferPass.cpp`.
- Shell now loads SPIR-V, temporarily adopts scene pipeline layouts for Rhi pipeline creation, and syncs native read-only mirrors via `RhiVulkan::TextureGetVk*`, `RenderPassGetVk`, `FramebufferGetVk`, and `PipelineGetVk` for existing barrier/descriptor shells.
- `Vk_GBufferState` embeds `Gfx_GBufferPass::PassState`; legacy native fields are mirrors only until D1 and adjacent descriptor shells are simplified.

**Acceptance:**

- `rg "vkCreate|vmaDestroy|CreateImage\\(|CreateImageView|Vk_Pipeline|VkInit|Vk_VertexLayout" VulkanDesktop/RenderCore/Vk_GBufferPass.cpp` ✅ zero hits.
- `Gfx_GBufferPass.*` has no Vulkan API/type dependency.
- Resize cascade entry points still route through existing shell orchestration.

**Verification:** `Verify-CI.ps1` ✅ (clang-format, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ (default + `--gpu-cull`) · `FORCE_MATERIAL_BATCH=1 Verify-Smoke.ps1 -SkipGpuCull -SmokeFrames 60 -SmokeSeconds 3` ✅.

---

## Track D — Sync bookkeeping convergence

### FND-D1 — Single layout tracker ✅ (2026-08-05)

**Backend tracker (`Vk_RhiBackend.cpp`):**

- `TextureRecord` now owns `myCurrentLayout` for every Rhi-owned and adopted texture.
- Rhi image barriers update the texture record; `DeviceTransitionTextureLayout` and `DeviceUploadTexture2D` update the same tracker.
- Rhi render-pass records retain attachment final layouts; framebuffer records retain attachment texture ids. `CommandListEndRenderPass` applies final layouts back to the attached texture records.
- Added `RhiVulkan::TextureGetVkLayout` and `RhiVulkan::TextureNoteVkLayout` as the RenderCore-only escape hatch for remaining native barrier issuers.
- `TextureAdopt` now marks adopted texture ids as non-owned, matching the rest of A1's adopt table contract.

**Native issuer migration:**

- GBuffer depth barriers in `Vk_FgBarrierCompiler` now read/write backend-tracked layout instead of `Vk_GBufferState::myDepthLayout`.
- Shadow depth transitions in `Vk_ShadowMapPass` now read/write backend-tracked layout instead of `Vk_ShadowMapState::myDepthLayout`.
- AO raw/half/bent/blur compute layout handoff now seeds from and writes back to backend texture records; `Vk_AoPassLayouts.cpp` and `Vk_AoPassInternal.h` were deleted.
- PostProcess scene/bloom/TAA layout handoff now seeds from and writes back to backend texture records; `Vk_PostProcessPassLayouts.cpp` and `Vk_PostProcessPassInternal.h` were deleted.
- GBuffer and hybrid frame graph render-pass begin/end now use the original Rhi renderpass/framebuffer handles so backend final-layout application updates the owning texture records.

**Acceptance:**

- `rg "myDepthLayout|\\w+PassLayouts\\.cpp|Vk_AoPassInternal|Vk_PostProcessPassInternal|Vk_AoPassDetail|Vk_PostProcessPassDetail" VulkanDesktop` ✅ zero hits.
- `Verify-CI.ps1` ✅ and smoke paths below are clean.

**Verification:** `Verify-CI.ps1` ✅ (clang-format, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ (default + `--gpu-cull`) · `FORCE_MATERIAL_BATCH=1 Verify-Smoke.ps1 -SkipGpuCull -SmokeFrames 60 -SmokeSeconds 3` ✅.

---

## Track E — Layer hygiene & naming

### FND-E1 — ObjectiveRuntime relocation ✅ (2026-08-05)

- Moved `Gfx_ObjectiveRuntime.{h,cpp}` from `Gfx/` to `Gfx/Scene/`, beside `Gfx_SceneObjectiveDesc`.
- Updated App/Util includes and VS project/filter entries.
- Kept `Gfx/VFX/` untouched for S11 particles.

### FND-E2 — Gfx hygiene pack ✅ (2026-08-05)

- Removed duplicate shadow-map size constant from `Vk_ShadowMapPass`; RenderCore now uses `Gfx_ShadowMapPass::kMapSize` as the single source.
- Moved `Gfx_ComputeHiZMipLevelCount` into `Gfx_DepthPyramidPass.h` and removed the cross-dir dependency on `Gfx_AoSettings.h`.
- Extracted `Gfx_RenderFlags` into `Gfx/Gfx_RenderFlags.h`; `Gfx_SceneDesc.h` no longer includes runtime `Gfx_SceneSoA.h` just for flags.
- Removed `Gfx_DrawExtract.cpp`'s material-table-generation global and setter. Material table generation now flows through `Gfx_FramePrepInput` → `Gfx_ViewPacketBuildParams` → `Gfx_FrameDrawStreamParams` → `Gfx_ExtractDrawInstances`.

### FND-E3 — `Vk_Renderer` pass-state aggregation ✅ (2026-08-05)

- Added `RenderCore/Vk_PassStates.h` as the single include site for pass-state headers.
- Replaced individual public pass-state members on `Vk_Renderer` with `Vk_PassStates myPasses`.
- Mechanically migrated pass-state references to `aCore.myPasses.myXxxState`; settings DTOs and contexts remain separate as planned.
- `Vk_Renderer.h` pass-state header includes now collapse to `Vk_PassStates.h`.

### FND-E4 — Naming + pairing cleanup ✅ (2026-08-05)

- Renamed `Vk_FrameGraph.{h,cpp}` to `Vk_HybridFrameExecutor.{h,cpp}` and migrated context/namespace/type names.
- Updated Gfx frame-plan/pass-id/render-pipeline comments to describe frame planning and the RenderCore hybrid executor without stale `Vk_FrameGraph` references.
- Inverted AO temporal callback ownership: RenderCore precomputes temporal read/write indices and updates temporal descriptors before `Gfx_AoPass::Record`; Gfx `RecordInput` now carries plain indices/history state and no function pointer back into RenderCore.
- Added clip-convention comments to `Gfx_VulkanStyleProjection` and `Gfx_MakeVulkanOrthoReverseZ` clarifying the names describe the viewport/depth contract, not a backend dependency.

**Acceptance:**

- `rg "Vk_FrameGraph|FrameGraph|myPrepareTemporalDescriptors|myPrepareTemporalUser|Gfx_SetMaterialTableGenerationForExtract|Vk_ShadowMapState::kMapSize|#include \"\.\./PostEffect/Gfx_AoSettings.h\"" VulkanDesktop` ✅ zero hits.
- `rg "#include \"Vk_(AoPass|ClusterBuildPass|DeferredLightingPass|DepthPyramidPass|GBufferPass|GpuCull|IblResources|PostProcessPass|ShadowAoSoftPass|ShadowMapPass|SsrPass)\\.h\"" VulkanDesktop/RenderCore/Vk_Renderer.h` ✅ zero hits.

**Verification:** `Verify-CI.ps1` ✅ (clang-format, MSBuild Debug|x64, shader drift, GfxTests) · `Verify-Smoke.ps1` ✅ (default + `--gpu-cull`) · `FORCE_MATERIAL_BATCH=1 Verify-Smoke.ps1 -SkipGpuCull -SmokeFrames 60 -SmokeSeconds 3` ✅.

**Optional:** FND-E5 descriptor adopt cache remains unstarted; per plan it is measurement-gated and not required for Track E hygiene closure.

---

## Next (per epic kickoff order)

1. Optional B3/E5 follow-ups if profiling or resize work justifies them.
2. Close FND epic and hand queue back to S10-H if optional items are deferred.
