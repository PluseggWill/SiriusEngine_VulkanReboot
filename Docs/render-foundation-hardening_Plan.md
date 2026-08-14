# Epic Plan: render-foundation-hardening

**Status:** Planned (2026-08-03) — lands **before S10-H** in the Active-Plan queue
**Scope:** VulkanDesktop three-layer split (`RenderCore` Vulkan backend / `Rhi` opaque API / `Gfx` render logic) — robustness, Rhi surface completion, geometry-path migration, sync-bookkeeping convergence, layer hygiene
**Related:** [`Active-Plan.md`](Active-Plan.md) · [`EngineArchitecture.md`](EngineArchitecture.md) · Closed [`Archived/plans/gfx-rhi-ownership-completion_Plan.md`](Archived/plans/gfx-rhi-ownership-completion_Plan.md) · [`vulkan-rhi-hardening-epic_Plan.md`](vulkan-rhi-hardening-epic_Plan.md) (WSI/upload track, separate) · Bindless maint: [`Archived/plans/shader-bindless-policy_Plan.md`](Archived/plans/shader-bindless-policy_Plan.md)

## Naming

- **Epic ID:** `FND-*` task codes below (e.g. `FND-A1`).
- **Vibe kickoff:** one track/task at a time → own `Docs/{task-name}_Plan.md` + `_Progress.md` pair (one WIP pair max). This epic stays the **design reference**.

## Executive summary

Source: three-layer architecture review (2026-08-03). Static verification confirmed **zero boundary violations** (Gfx: no `vulkan.h`/`RenderCore` includes, no `vk*` calls; Rhi public headers: no Vulkan types; RenderCore: no `App/`/`Platform/` includes). The documented transition state is real: 9 effect passes migrated to `Gfx_*Pass` via Rhi; `Vk_*Pass` shells are orchestration-only.

The gaps the review found, which this epic closes:

| Area | Assessment | Epic track |
|------|-----------|------------|
| Layer boundaries (includes/calls) | A — enforced in practice | — (keep green) |
| Rhi handle robustness | C — dual-mode id/pointer encoding, no generation, silent bad destroy | **A** |
| Rhi command surface | D+ for geometry — no indirect draw / fill / buffer copy / clear-attachments / IndirectCommandRead | **B** |
| Geometry raster path | 0% migrated — `Vk_ScenePasses` 17 vkCmd, `Vk_GpuCull` native, `Vk_GBufferPass` native creates | **C** |
| Layout bookkeeping | 3 parallel trackers (Gfx `LayoutState` / Vk shells / file-scope globals) | **D** |
| Layer hygiene | Dead code, gameplay logic in Gfx, god-header state aggregation, naming drift | **E** |

**Goal end-state (matches `EngineArchitecture.md` long-term):** RenderCore = Vulkan backend (`Vk_RhiBackend`) + WSI/frame submit + scene descriptor system + resource tables. Everything that records draws or creates render targets lives in Gfx via Rhi. Forward path RP ownership stays RenderCore (locked note unchanged).

## Non-goals (epic-wide)

- Second RHI backend (D3D12/Metal); true auto-barrier frame graph; dynamic rendering migration.
- Forward path render-pass/framebuffer ownership move (swapchain WSI stays RenderCore; only its **draw recording** is shared via C2).
- IBL cubemap image ownership move (stays `Vk_IblResources` per locked note).
- `vulkan-rhi-hardening` Track D (present history / `maintenance1`) — separate epic, S21.
- Feature work (S10-H content debt, S11 particles) — this epic is the prerequisite, not a bundle.
- Behavior/visual changes: every track must land parity-preserving.

## Dependency graph

```mermaid
flowchart TB
  A1[FND-A1 handle robustness]
  A2[FND-A2 dead code purge]
  B1[FND-B1 indirect + transfer cmd surface]
  B2[FND-B2 vertex-input desc in Rhi]
  B3[FND-B3 deferred destruction — stretch]
  C1[FND-C1 GpuCull to Gfx/Rhi]
  C2[FND-C2 scene draw record to Gfx]
  C3[FND-C3 GBuffer resources to Gfx]
  D1[FND-D1 layout tracker unification]
  E1[FND-E1 ObjectiveRuntime out of Gfx root]
  E2[FND-E2 Gfx hygiene pack]
  E3[FND-E3 Vk_PassStates aggregation]
  E4[FND-E4 naming + pairing cleanup]
  E5[FND-E5 descriptor adopt cache — optional]

  A1 --> D1
  B1 --> C1
  B1 --> C2
  C1 --> C2
  B2 --> C3
  C2 --> C3
  A1 --> B3
  C2 -.->|fewer native issuers| D1
```

**Parallel OK:** A2 ∥ anything; E1/E2 ∥ B–D; E3 ∥ anything (single mechanical PR, rebase carefully); D1 can start after A1 but is cheaper after C2.

---

## Track A — Robustness floor (P0)

**Why first:** correctness/robustness, small diffs, zero behavior change, de-risks everything after.

### FND-A1 — Rhi handle unification + strict validation

**Problem:** `Vk_RhiBackend.cpp` mixes two handle encodings in one `uint64_t` space: table ids for owned resources vs **pointer bit-patterns** for adopted ones (`PipelineAdopt`/`BufferAdopt`/… `:1908-1974`), resolved by table-lookup-then-`reinterpret_cast` fallback (`ResolvePipeline` `:451-459`, `ResolveVkBuffer` `:753-762`, `BufferGetVk` `:2016-2027`, `DescriptorSetLayoutGetVk` `:2065-2074`). No tag bit, no generation; `DeviceDestroyBuffer` on unknown id is a silent no-op (`:907-911`). A stale adopted handle is a **dangling pointer dereference**, not a detectable error.

**Touch:**

- `VulkanDesktop/RenderCore/Vk_RhiBackend.{h,cpp}` — adopt paths + all `Resolve*`
- `VulkanDesktop/Rhi/Rhi_Handles.h` — contract comment only
- `VulkanDesktop/GfxTests/` — stale-handle tests

**Steps:**

1. Make **all** adopt paths insert non-owning records into the id tables (extend the `TextureAdopt` pattern — `myOwned=false` record, `:1950-1968` — to buffer/pipeline/pipelineLayout/descriptorSet/setLayout/renderPass/framebuffer). Allocate fresh ids from `myNextResourceId`.
2. Delete every `reinterpret_cast` decode fallback in `Resolve*`; unknown id → fail-closed (return null) + one-shot `[RHI]` error log.
3. `DeviceDestroy*`: unknown id → one-shot error log (Debug), still no-op; adopted records erase table entry only (already the rule).
4. Double-adopt of the same native handle is allowed (returns distinct ids) — document; do not dedupe in v1.
5. GfxTests (headless): adopt-fake-handle → destroy → use-after-destroy is a safe fail-closed no-op; table-path destroy of unknown id does not crash.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| A1-V1 | `rg "reinterpret_cast< Vk" Vk_RhiBackend.cpp` — zero decode fallbacks left (adopt encode site may still cast **into** table records) |
| A1-V2 | GfxTests new stale-handle cases green; `Verify-CI.ps1` exit 0 |
| A1-V3 | Validation layers clean on `stress.json` smoke (adopted swapchain/shadow handles exercised) |

**Risk:** Slight per-resolve cost (one extra map lookup) — negligible vs command recording. Public `Rhi_*` headers unchanged.

---

### FND-A2 — Dead code purge (verified list)

**Problem:** Verified dead weight that invites drift/confusion (review 2026-08-03, grep-confirmed):

| Dead item | Evidence |
|-----------|----------|
| `Vk_GBufferPass.cpp:271-376` anonymous-ns duplicates | Live versions in `Vk_FgBarrierCompiler.cpp` / `Vk_FrameGraph.cpp:28`; zero call sites for the copies |
| `Vk_FgResourceRegistry.{h,cpp}` | No include/use anywhere (vcxproj entry only) |
| `Vk_Window.{h,cpp}` | Empty stub class |
| `Vk_Texture.h` | 0-byte file |
| `Vk_SceneGpuContext::myRenderObjects` (`Vk_SceneGpuContext.h:44`) | Declared, never read/written (check `Vk_RenderObject` type refs before deleting the type) |
| `Gfx_PostProcessPass.h:195-199` legacy aliases | `ComputePassState` / `ComputePipelinesInitDesc` / `CreateComputePipelines` / `DestroyComputePipelines` — migrate call sites to canonical names first |

**Touch:** the files above + `VulkanDesktop.vcxproj(.filters)` + call sites of the aliases.

**Steps:**

1. Per item: `rg` full-repo (code + vcxproj + docs) → migrate remaining references → delete → remove project entries.
2. One PR, no logic edits; keep commit message listing each deletion for archaeology.

**Acceptance:** `Verify-CI.ps1` + `Verify-Smoke.ps1` exit 0; no references to deleted symbols.

---

## Track B — Rhi surface completion (P1 prerequisite)

**Why:** Track C is blocked on exactly these gaps (measured against real call sites, not speculation).

### FND-B1 — Indirect-draw + transfer command surface

**Problem:** Geometry/cull recording cannot go through Rhi today: no `DrawIndexedIndirect` (used `Vk_ScenePasses.cpp:87`), no `FillBuffer` (`Vk_GpuCull.cpp:198`), no `CopyBuffer` (one-shot uploads `Vk_ResourceContext.cpp:279-309` — optional here), no `ClearAttachments` (PiP `Vk_ScenePasses.cpp:427-517`), `Rhi_Access` lacks `IndirectCommandRead` (`Vk_GpuCull.cpp:213-215` writes it natively). `Rhi_PipelineStage::DrawIndirect` exists with no consumer — enum ahead of API.

**Touch:**

- `VulkanDesktop/Rhi/Rhi_CommandList.h`, `Rhi_Enums.h`
- `VulkanDesktop/RenderCore/Vk_RhiBackend.cpp` — implementations
- `VulkanDesktop/GfxTests/` — headless fail-closed coverage

**Steps:**

1. `CommandListDrawIndexedIndirect(list, buffer, offsetBytes, drawCount, strideBytes)` (+ `CommandListDrawIndirect` only if a consumer appears — else skip).
2. `CommandListFillBuffer(list, buffer, offsetBytes, sizeBytes, value)`; `CommandListCopyBuffer(list, {src,dst,sizeBytes})` (device-level upload helpers keep working unchanged).
3. `CommandListClearAttachments(list, {color|depthStencil, clearValue, rect})` — scoped to current RP.
4. `Rhi_Access::IndirectCommandRead` (+ `VertexAttributeRead` — mesh VB barriers will want it) → map in `ToVkAccess`.
5. Headless GfxTests: all new entry points fail-closed without logical device.
6. Contract comments: indirect buffer must be created `Rhi_BufferUsage::Storage|TransferDst`-compatible; document the `DrawIndirect` stage bit pairing.

**Acceptance:** GfxTests green; `Verify-CI.ps1` exit 0; API review: no Vulkan type leaks in headers.

---

### FND-B2 — Vertex-input description moves into Rhi (cut backend→Gfx dependency)

**Problem:** `GraphicsPipelineDesc` offers only `myStandardGfxVertexInput`; the backend hardcodes the `Gfx_Vertex` layout (`Vk_RhiBackend.cpp:1603-1616`) and `#include "../Gfx/Gfx_Vertex.h"` (`:3`) — the RHI implementation knows an engine content type. `myTopology` is silently ignored (`:1621`).

**Touch:**

- `VulkanDesktop/Rhi/Rhi_Device.h` (+`Rhi_Enums.h`: `Rhi_VertexFormat`)
- `VulkanDesktop/RenderCore/Vk_RhiBackend.cpp` — translate + drop the Gfx include
- `VulkanDesktop/Gfx/Gfx_Vertex.h` — owns the standard-layout helper
- Gfx passes creating graphics pipelines (ShadowMap / DeferredLighting / PostProcess tonemap)

**Steps:**

1. Add `Rhi_VertexFormat` (only formats in use: `R32G32B32_Sfloat`, `R32G32_Sfloat` — extend on demand) + `VertexInputDesc { bindings[], attributes[] }` on `GraphicsPipelineDesc` (pointer+count style, matching existing desc conventions).
2. Backend translates to `VkVertexInput*CreateInfo`; **delete** `../Gfx/Gfx_Vertex.h` include and the hardcoded table.
3. Gfx side: `Gfx_Vertex.h` adds `Gfx_MakeStandardVertexInputDesc()` returning the Rhi desc (static constexpr arrays) — single source for the standard layout.
4. Migrate all graphics-pipeline creators off `myStandardGfxVertexInput`; remove the bool.
5. Honor `myTopology` with explicit mapping (`TriangleList` only today; reject others fail-closed with log).

**Acceptance:** `rg "#include.*Gfx" RenderCore/Vk_RhiBackend.cpp` = 0 hits; smoke parity on `stress.json` + `demo.json`.

---

### FND-B3 — Per-frame deferred destruction in Rhi backend *(stretch)*

**Problem:** Backend destroys immediately (`vmaDestroyBuffer` at `Vk_RhiBackend.cpp:917`, image/view at `:967-973`); safety relies on caller `vkDeviceWaitIdle` at 10+ pass sites (`Vk_SsrPass.cpp:131,148`, `Vk_AoPass.cpp:215,230`, `Vk_DepthPyramidPass.cpp:75,88`, `Vk_ShadowAoSoftPass.cpp:132,147`, `Vk_ClusterBuildPass.cpp:81,94`, `Vk_DeferredLightingPass.cpp:351,375`, `Vk_PostProcessPass.cpp:433`, `Vk_ShadowMapPass.cpp:129`). Any new path missing the idle = instant UAF; resize = full-device stall.

**Touch:** `Vk_RhiBackend.cpp` (retirement lists keyed by retire-frame), `Rhi_Device.h` (`DeviceCollectGarbage(device, completedFrameIndex)`), frame-submit hook (`Vk_Renderer::DrawFrameGpu` / `Vk_FrameCmd`), pass `RecreateForExtent` sites.

**Steps:**

1. `DeviceDestroy*` on owned records → move native handles to per-type retirement list stamped with current frame index; erase table entry immediately (handles die synchronously, GPU objects die late).
2. `DeviceCollectGarbage` called once per frame after fence wait: free entries older than `MAX_FRAMES_IN_FLIGHT`.
3. Remove pass-level `vkDeviceWaitIdle` from `RecreateForExtent` paths one pass at a time; **keep** idle at shutdown, scene unload, and swapchain recreate (WSI host still owns its idle — separate epic).
4. Validation on: rapid resize 30 s soak, no in-use destroy errors; log retired-count per recreate.

**Acceptance:** validation clean under resize soak; zero `vkDeviceWaitIdle` in pass recreate paths; memory stable.

**Gate:** stretch — land only after A1; may slip past Track C without blocking it.

---

## Track C — Geometry path migration (P1 mainline)

**Why:** the review's largest gap. End state: every `vkCmdDraw*` / cull dispatch / GBuffer create goes through Rhi from Gfx; RenderCore records only WSI render-pass begin/end (forward), ImGui, and cross-pass barriers.

**Maint contract:** scene-pass recording touches the bindless dual path — read [`shader-bindless-policy_Plan.md`](Archived/plans/shader-bindless-policy_Plan.md) §Maintenance contract first; **batch (`FORCE_MATERIAL_BATCH`) and bindless must stay visually in parity**.

### FND-C1 — `Vk_GpuCull` → `Gfx_GpuCull` (Rhi compute pass)

**Problem:** Only un-migrated pass: `Vk_GpuCullState` holds raw `VkPipeline/VkPipelineLayout/VkDescriptorSetLayout/VkDescriptorPool` (`Vk_GpuCull.h:9-14`); `Vk_GpuCull.cpp` records natively (`:194-215`). `Gfx/Culling/Gfx_GpuCull.*` is today only the CPU parity reference — keep that role, add the GPU pass beside it.

**Depends:** B1 (FillBuffer, IndirectCommandRead, dispatch already exists).

**Touch:**

- `VulkanDesktop/Gfx/Culling/Gfx_GpuCull.{h,cpp}` — add `PassState` + `Create/Record/Destroy` (same shape as other Gfx passes; SPIR-V bytes injected)
- `VulkanDesktop/RenderCore/Vk_GpuCull.{h,cpp}` — shrink to shell: SPIR-V load + frame-buffer adoption + CPU bookkeeping
- `VulkanDesktop/RenderCore/Vk_FrameGraph.cpp` — indirect-buffer selection hands Rhi handles
- `VulkanDesktop/RenderCore/Vk_FrameData.h` — pre-adopt per-frame cull input/output SSBOs as `Rhi_Buffer` (see C2 step 1 for the pre-adopt pattern)

**Steps:**

1. `Gfx_GpuCull::PassState`: Rhi pipeline/layout/pool/sets; `CreatePipeline(spirvBytes, layouts)`; `Record(cmd, {frameIndex, entityRecordSet, indirectBuffers, drawCount})` — FillBuffer counter → barrier → dispatch → barrier (`IndirectCommandRead`), all Rhi.
2. Vk shell: loads SPIR-V once; adopts per-frame SSBOs; calls `Gfx_GpuCull::RecordDispatches`; keeps `aGpuCullEnabled` policy.
3. Keep `Gfx_AreCpuGpuCullVisibleSlotsEqual` parity test untouched (G1 contract).

**Acceptance:** gpu-cull ON: `stress.json` smoke green, validation clean, zero `vkCmd*` in `Vk_GpuCull.cpp`; parity test green; gpu-cull OFF path unchanged.

---

### FND-C2 — Scene draw recording → Gfx (`Vk_ScenePasses` peel)

**Problem:** 17 `vkCmd*` in `Vk_ScenePasses.cpp`: per-draw VB/IB/descriptor/draw (`RecordSingleIndexedDraw` `:56-93`), opaque/transparent packet loops (`:397-425`), PiP (`:427-517`, uses `vkCmdClearAttachments`), forward chain (`RecordForwardLit` `:237-395`). These run **inside** Gfx-opened render passes via native calls (`Vk_FrameGraph.cpp:71-108`) — the mixed-recording seam.

**Depends:** B1 (indirect draw, ClearAttachments, access bits). B2 not required (pipelines stay RC-created; only **binding** moves).

**Touch:**

- New `VulkanDesktop/Gfx/Gfx_SceneDrawRecord.{h,cpp}` (Gfx root, beside `Gfx_DrawBatch`) — consumes `Gfx_FrameRenderPacket` + adopted handle tables
- `VulkanDesktop/RenderCore/Vk_ScenePasses.{h,cpp}` — shrink to: forward swapchain RP begin/end + clear values + calling Gfx record
- Pre-adopt caches: `Vk_ResourceTables` (mesh VB/IB → `Rhi_Buffer`, once at load), `Vk_GfxPipelineCache`/`Vk_SceneGpuContext` (scene pipelines → `Rhi_Pipeline`), `Vk_FrameData` (per-ring Set 0/1/2 + indirect buffers → `Rhi_DescriptorSet`/`Rhi_Buffer`)
- `VulkanDesktop/RenderCore/Vk_FrameGraph.cpp` — call Gfx record between `Gfx_HybridDeferredPass` Begin/End

**Steps:**

1. **Pre-adopt pattern** (also used by C1/C3): at scene load / pipeline create / frame-data init, wrap native handles into `Rhi_*` ids stored beside the native ones. No per-frame adopt churn for steady-state handles (interacts with E5).
2. Define `Gfx_SceneDrawRecord::Input`: packet + per-view `{frameSet, materialSetOrBindlessSet, objectSlabSet}` + pipeline table (permutation → `Rhi_Pipeline`) + mesh table (meshId → `{vb, ib}`) + indirect buffer + view/viewport data. Plain structs, Rhi handles only.
3. Port `RecordSingleIndexedDraw` + opaque/transparent loops to Rhi (`BindVertexBuffer`/`BindIndexBuffer`/`BindDescriptorSet` dynamic offsets/`DrawIndexedIndirect`; legacy `DrawIndexed` fallback path kept). `drawTag` → `CommandListBeginDebugLabel`.
4. Port PiP (`RecordHybridPiPViews`) using `CommandListClearAttachments`; viewport/scissor already in Rhi.
5. Bindless branch and batch branch **both** ported in the same PR (maint contract); no `if (bindless)` left in RenderCore draw code.
6. Forward: swapchain RP begin/end + clear values stay native in `Vk_ScenePasses`; the inner per-draw loop calls the same Gfx record (shared code, RC-owned RP).

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C2-V1 | `rg "vkCmd" Vk_ScenePasses.cpp` — only forward RP begin/end + clear-values remain |
| C2-V2 | `demo.json` (PiP multi-view) + `sponza_imported.json` visual parity, hybrid + `--preset ForwardLit` both |
| C2-V3 | `FORCE_MATERIAL_BATCH` run visually matches bindless run (maint contract) |
| C2-V4 | `stress.json` CI smoke + validation clean; `Verify-CI.ps1` exit 0 |

---

### FND-C3 — GBuffer resources + pipelines → `Gfx_GBufferPass`

**Problem:** `Vk_GBufferPass.cpp` (517 lines) still natively creates GBuffer RP/FB (`:61-127`), MRT+depth images via VMA (`:205-247`) and graphics pipelines (`RebuildGBufferPipelines` `:378+`). (Its dead barrier duplicates were removed in A2.)

**Depends:** C2 (draw record moved), B2 (vertex-input desc for the GBuffer pipeline).

**Touch:**

- New `VulkanDesktop/Gfx/Lighting/Gfx_GBufferPass.{h,cpp}` — `PassState` owns images/RP/FB/pipeline via Rhi; SPIR-V injected
- `VulkanDesktop/RenderCore/Vk_GBufferPass.{h,cpp}` — shrink to shell: SPIR-V load, `RecreateForExtent` cascade orchestration, expose `VkImage` to `Vk_FgBarrierCompiler` via `RhiVulkan::TextureGetVkImage`
- `VulkanDesktop/RenderCore/Vk_Renderer.h` — member type swap (`myGBufferState` embeds `myGfx` like sibling passes)

**Steps:**

1. `Gfx_GBufferPass::CreateResources({extent, formats, spirv…})` / `CreatePipeline` / `Destroy*`; MRT `RenderPassDesc` (color indices already supported) + `GraphicsPipelineDesc.myColorAttachmentCount` + B2 vertex input.
2. Vk shell: extent-change cascade (`RecreateForExtent` chain to DepthPyramid/SSR/AO/Soft/Post/Deferred stays in shell until D1/B3 simplify it); `TextureGetVkImage` for the three `Vk_FgBarrierCompiler` entry points (barrier compiler stays native — RenderCore cross-pass role).
3. Descriptor flow unchanged: AO/SSR/HiZ/Deferred adopt GBuffer textures exactly as today (works identically for Gfx-owned textures).
4. `Vk_GBufferState.myDepthLayout` CPU tracker stays until D1 absorbs it.

**Acceptance:** zero `vkCreate*` / VMA calls in `Vk_GBufferPass.cpp`; resize smoke (extent cascade) green; validation clean; `stress.json` + `sponza_imported.json` parity.

**Forward path note (locked):** swapchain RP/FB/MSAA/depth ownership stays RenderCore (`Vk_SwapchainHost`); out of scope here by design.

---

## Track D — Sync bookkeeping convergence (P1)

### FND-D1 — Single layout tracker (absorb Gfx/RC/globals into backend)

**Problem:** Three parallel layout books: per-pass `Gfx_*Pass::LayoutState`, Vk-shell members (`myGBufferState.myDepthLayout`, `myShadowMapState.myDepthLayout`), and file-scope globals (`Vk_AoPassLayouts.cpp` 4 globals, `Vk_PostProcessPassLayouts.cpp` 5 globals), bridged by `Vk_FrameCmd.cpp:34-76` conversions at record boundaries. Adding one pass = syncing 3–4 places.

**Depends:** A1 (all textures — including adopted — carry table records). Cheaper after C2/C3 (fewer native issuers to notify).

**Touch:**

- `VulkanDesktop/RenderCore/Vk_RhiBackend.cpp` — `TextureRecord.myCurrentLayout`, updated by every Rhi mutation (barrier / RP begin-end final layout / upload / one-shot transition / adopt-with-initial)
- `RhiVulkan::TextureNoteVkLayout(device, texture, layout)` — escape hatch for **native** issuers (`Vk_FgBarrierCompiler`, `Vk_ShadowMapPass` native barriers, swapchain depth copy)
- Gfx passes: delete `LayoutState` + note-take/note-get plumbing; Vk shells: delete mirror members; delete `Vk_AoPassLayouts.cpp` / `Vk_PostProcessPassLayouts.cpp` (+`Internal.h` if emptied)
- `Vk_FrameCmd` conversion helpers — delete if unused after

**Steps:**

1. Backend tracks layout per texture record; `CommandListPipelineBarrier` accepts a documented "use tracked" mode for `myOldLayout` (explicit values still allowed and **validated in Debug** against the tracker — one-shot log on mismatch).
2. Native barrier issuers call `TextureNoteVkLayout` immediately after (swapchain/FB-only images that never enter Rhi stay native-tracked — out of scope).
3. Migrate passes one family at a time (shadow depth → GBuffer depth → AO/SSR/Post histories), deleting the parallel books as each lands.
4. Debug validation stays compiled in Debug builds; Release keeps zero-cost path.

**Acceptance:** validation layers clean on `stress.json` + `sponza_imported.json` + resize soak; single tracker (grep: no `myDepthLayout` mirrors, no `*PassLayouts.cpp`); visual parity everywhere.

---

## Track E — Layer hygiene & naming (P2/P3)

Small, independent, parallel-friendly. Land between bigger PRs.

### FND-E1 — `Gfx_ObjectiveRuntime` out of Gfx root; VFX placeholder decision

**Problem:** gameplay win/lose logic in the render layer (`Gfx/Gfx_ObjectiveRuntime.*`), consumed by `App/Application.cpp` **and** `Util/Util_ObjectivePanel` — so `App/` is not a viable home (Util may not include App). `Gfx/VFX/` is an empty `.gitkeep` dir.

**Steps:**

1. Move to `Gfx/Scene/` (next to its data `Gfx_SceneObjectiveDesc` in `Gfx_SceneDesc.h:65-70`); fix includes in App + Util; update vcxproj/filters. Comment header: "gameplay runtime parked beside scene data until a Sim layer exists (P-Sim)".
2. Keep `Gfx/VFX/` (S11 particles fills it next) — add nothing.

**Acceptance:** build + `Verify-CI.ps1` green; no logic change.

### FND-E2 — Gfx hygiene pack (four micro-fixes, one PR)

| # | Item | Fix |
|---|------|-----|
| 1 | `kMapSize=2048` duplicated (`Gfx_ShadowMapPass.h:17`, `Vk_ShadowMapPass.h:16`) | Single source in `Gfx_ShadowMapPass.h`; Vk shell references it (already includes the pass header) |
| 2 | `Gfx_ComputeHiZMipLevelCount` stranded in `Gfx_AoSettings.h:7-9`; `Culling/Gfx_DepthPyramidPass.cpp:3` cross-dir include of `../PostEffect/Gfx_AoSettings.h` | Move wrapper beside its `Gpu_ComputeHiZMipLevelCount` contract or into `Gfx_DepthPyramidPass.h`; fix includes both ways |
| 3 | `Scene/Gfx_SceneDesc.h:10` includes `Gfx_SceneSoA.h` only for `Gfx_RenderFlags` | Extract `Gfx_RenderFlags` → `Gfx/Gfx_RenderFlags.h`; both include it; schema header no longer depends on runtime store |
| 4 | `static gMaterialTableGeneration` (`Gfx_DrawExtract.cpp:11`) + setter — unowned global | Thread generation through the extract input DTO (`Gfx_ViewPacketBuild` call chain); delete global + setter; update App/RC callers |

**Acceptance:** GfxTests (extract/sort-key cases updated) + `Verify-CI.ps1` green; sort keys bit-identical for same inputs.

### FND-E3 — `Vk_Renderer` pass-state aggregation (mechanical)

**Problem:** 12 pass-state members + 4 contexts + 4 settings DTOs public on `Vk_Renderer` (`Vk_Renderer.h:285-357`); header includes 13 pass headers (`:36-49`). Every new pass (S11+ adds several) grows the god header.

**Steps:**

1. New `RenderCore/Vk_PassStates.h`: struct holding the 12 `Vk_*State` members (one include site for the pass headers).
2. `Vk_Renderer` holds `Vk_PassStates myPasses;`; mechanical rename `aCore.myXxxState` → `aCore.myPasses.myXxxState` across RenderCore (scripted search/replace per member; no logic edits).
3. Do **not** touch settings DTOs / contexts in this PR (separate policy discussion).

**Acceptance:** `Verify-CI.ps1` green; `Vk_Renderer.h` pass-header includes collapse to 1; zero diff beyond the rename.

### FND-E4 — Naming & pairing-protocol cleanup

1. **Rename** `Vk_FrameGraph{,.h,.cpp}` → `Vk_HybridFrameExecutor` (it is a linear plan executor + native-barrier call sites, not a frame graph); update `Gfx_FramePlan.h:12` ("Record stays in RenderCore until E4") and `Gfx_PassId.h:6` (historical `Vk_FrameGraphPassId` reference) comments.
2. **AO temporal callback inversion** (`Gfx_AoPass.h:65-69`: `RecordInput` carries raw index pointers + a function pointer back into RC): restructure so the shell pre-computes temporal read/write set selection and passes plain indices; Record does not call back. Goal: no function pointers in any Gfx `RecordInput`.
3. Header-comment sweep where Gfx names encode the backend (`Gfx_VulkanStyleProjection`, `Gfx_MakeVulkanOrthoReverseZ` in `Gfx_LightingMath.h`): keep names (they document the clip convention contract), add one-line "clip-convention contract, not an API dependency" comment.

**Acceptance:** build + smoke green; grep: no stale `Vk_FrameGraph` references.

### FND-E5 — Descriptor adopt-churn cache *(optional)*

**Problem:** per-update adopt/destroy pairs (e.g. `Vk_DeferredLightingPass.cpp:158-223` adopts/releases ~9 textures per descriptor update; temporal ping-pong rebinds some sets per frame).

**Steps:** cache adopted `Rhi_Texture`/`Rhi_DescriptorSet` wrappers in the owning Vk-shell state keyed by native handle; invalidate on recreate; or add `RhiVulkan::TextureAdoptCached`. Measure first (CPU timing on `UpdateDescriptors` path); skip if noise.

**Acceptance:** no per-frame adopt/destroy pairs in steady state; validation clean.

---

## Doc sync (locked-policy checklist)

Per `.cursor/rules/docs-roadmap-arch-sync.mdc`, this epic **moves layer boundaries** (geometry record + GBuffer creation → Gfx) = locked-policy change:

| When | Edit |
|------|------|
| Epic open (now) | `Active-Plan.md` queue row #0 + hardening-index row + dependency-graph node; `Docs/README.md` open-plans list |
| C2/C3 land | `EngineArchitecture.md` §1 migration note (locked 2026-07-24) — rewrite: geometry record + GBuffer resources now in Gfx; RenderCore keeps backend + WSI + scene descriptors + forward RP |
| D1 lands | `EngineArchitecture.md` — layout-tracking becomes backend-owned (sync-policy narrative) |
| Epic close | Stub → `Archived-Plan.md`; move this file → `Docs/Archived/plans/`; clear queue row |

## Risks & mitigations

| Risk | Mitigation |
|------|-----------|
| Bindless/batch visual divergence during C2 | Same-PR dual-path port; `FORCE_MATERIAL_BATCH` run gate; maint contract review before kickoff |
| Pre-adopt caches go stale on hot reload / scene reload | Invalidate in `ReloadMaterialGpuResources` / `UnloadSceneGpuResources`; GfxTests for re-adopt |
| Native barrier issuers forget `TextureNoteVkLayout` (D1) | Debug-mode tracker validation logs mismatch once; validation layers catch real errors |
| E3 mechanical rename clashes with in-flight work | Single PR, land on a quiet tree, no logic edits |
| Forward path regression (C2 shares draw record) | `--preset ForwardLit` + `demo.json` golden compare in C2 acceptance |
| Scope creep into feature work | Epic closes before S10-H; anything not listed → Wishlist/backlog |

## Verification defaults (all tracks)

```powershell
powershell -File Scripts/Verify-CI.ps1        # build + GfxTests + stress.json smoke
powershell -File Scripts/Verify-Smoke.ps1     # short runtime smoke
```

Per-track extras as listed: `demo.json` PiP, `sponza_imported.json` visual parity, `FORCE_MATERIAL_BATCH` parity run, rapid-resize validation soak (B3/C3/D1).

---

## Task index (quick lookup)

| ID | Title | Track | Depends |
|----|-------|-------|---------|
| FND-A1 | Rhi handle unification + validation | A | — |
| FND-A2 | Dead code purge | A | — |
| FND-B1 | Indirect + transfer command surface | B | — |
| FND-B2 | Vertex-input desc in Rhi | B | — |
| FND-B3 | Deferred destruction *(stretch)* | B | A1 |
| FND-C1 | GpuCull → Gfx/Rhi | C | B1 |
| FND-C2 | Scene draw record → Gfx | C | B1 (C1 first) |
| FND-C3 | GBuffer resources → Gfx | C | C2, B2 |
| FND-D1 | Single layout tracker | D | A1 (cheaper after C2) |
| FND-E1 | ObjectiveRuntime relocation | E | — |
| FND-E2 | Gfx hygiene pack | E | — |
| FND-E3 | Vk_PassStates aggregation | E | — |
| FND-E4 | Naming + pairing cleanup | E | — |
| FND-E5 | Descriptor adopt cache *(optional)* | E | A1 |

## Suggested vibe kickoff order

1. `rhi-handle-robustness` (A1) + `dead-code-purge` (A2) — two small PRs, any order
2. `rhi-indirect-transfer-surface` (B1) — 1 PR
3. `gpucull-rhi-migration` (C1) — 1 PR (pilot for the pre-adopt pattern)
4. `scene-draw-record-migration` (C2) — 1–2 PRs (**largest; maint contract gate**)
5. `rhi-vertex-input-desc` (B2) → `gbuffer-rhi-migration` (C3)
6. `layout-tracker-unification` (D1)
7. E1–E4 interleaved as filler; B3/E5 optional slots
8. Close epic → reorder Active-Plan back to **S10-H**
