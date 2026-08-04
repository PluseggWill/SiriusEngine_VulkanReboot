# Progress — render-foundation-hardening

**Epic plan:** [`render-foundation-hardening_Plan.md`](render-foundation-hardening_Plan.md) (design reference; task details there)
**State:** WIP — Track A closed 2026-08-04; next: FND-B1 (indirect + transfer command surface)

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

## Next (per epic kickoff order)

1. **FND-B1** `rhi-indirect-transfer-surface` — `DrawIndexedIndirect` / `FillBuffer` / `CopyBuffer` / `ClearAttachments` + `IndirectCommandRead`/`VertexAttributeRead` access bits.
2. FND-C1 GpuCull → Gfx/Rhi (pilot for pre-adopt pattern).
