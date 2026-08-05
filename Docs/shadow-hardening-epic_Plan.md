# Epic Plan: shadow-hardening-epic

**Status:** Planned (2026-08-05)  
**Scope:** Directional shadow hardening for VulkanDesktop: current single-map stabilization, real CSM landing, caster culling/LOD, bias/filter correctness, contact-soft cost control, instrumentation, and regression gates.  
**Related:** [`Active-Plan.md`](Active-Plan.md) S13 Cascaded shadows · [`EngineArchitecture.md`](EngineArchitecture.md) · closed [`Archived/plans/khronos-shadow-map_Plan.md`](Archived/plans/khronos-shadow-map_Plan.md) · closed [`Archived/plans/shadow-audit-fix_Plan.md`](Archived/plans/shadow-audit-fix_Plan.md) · closed [`Archived/plans/contact-soft-ao_Plan.md`](Archived/plans/contact-soft-ao_Plan.md) · [`render-foundation-hardening_Plan.md`](render-foundation-hardening_Plan.md)

## Naming

- **Epic ID:** `SHD-*` task codes below.
- **Vibe kickoff:** one track/task at a time -> own `Docs/{task-name}_Plan.md` + `_Progress.md` pair if the task is split out for execution. This epic stays the design reference.
- **Feature name:** CSM means **real cascaded shadow maps**: multiple light view-projection matrices plus split selection in shaders. A single 2048 directional shadow map must never be called CSM.

## Executive Summary

Source: shadow review (2026-08-05). Current runtime shadow implementation is a single `2048x2048` directional depth map fitted to the full active opaque scene AABB. Shadow caster draw packets use pre-frustum-cull, pre-LOD opaque draw lists. Sampling uses one `sampler2DShadow`, one `lightViewProj`, fixed 3x3 PCF, and fixed Khronos-style depth bias. Optional contact softening does a full-resolution shadow visibility pack pass and two full-resolution compute blur passes.

The observed failures map directly to implementation gaps:

| Symptom | Root cause | Epic track |
|---------|------------|------------|
| Unwanted shadow ripples / moire | Single full-scene texel density, fixed bias, no normal/receiver bias, fixed PCF | **A**, **D** |
| Near shadow low quality despite expected CSM | CSM is not implemented; only one matrix and one shadow map exist | **C** |
| 150 FPS -> 30 FPS when shadows enabled | Full-scene shadow caster redraw, no shadow cull/LOD, per-draw record overhead, optional full-res contact-soft compute | **A**, **B**, **E**, **F** |

**Goal end-state:** Directional shadows are cascade-based, debug-measurable, stable under camera motion, and bounded in cost. Near camera receives high texel density through CSM. Shadow casters are culled and LOD-selected for shadow usage. Contact-soft is opt-in or reduced-cost. The pipeline exposes enough metrics to prevent future regressions.

## Current Contract Snapshot

The following is the baseline to replace or preserve deliberately:

| Area | Current implementation | Problem |
|------|------------------------|---------|
| Map count | `Gfx_ShadowMapPass::kMapSize = 2048` single texture | No near-field density scaling |
| Light fit | `Gfx_ComputeKhronosDirectionalShadowSetup(sunDir, fullSceneBounds, 2048)` | Full scene consumes all texels |
| Caster list | `myUnculledOpaque` copied before cull/LOD | Draws too much, often highest LOD |
| UBO | `Gpu_LightingGlobals::myLightViewProj` single matrix | Cannot select cascade |
| Sampling | `sampler2DShadow` + fixed 3x3 PCF | No cascade, no adaptive filter |
| Bias | Fixed `-1.4/-1.7` dynamic depth bias | Not scaled by world texel size/slope |
| Soft shadow/AO | Full-res pack + blur + blur when contact-soft enabled | Expensive and can smear aliasing |

## Non-goals

- Point/spot light shadows, cube-map shadows, translucent shadows, volumetric shadows.
- Replacing SSAO/GTAO/HBAO core algorithms.
- EVSM/MSM/VSM or moment shadow maps in this epic. Use hardware depth compare CSM first.
- Dynamic rendering migration or full frame graph rewrite.
- Mesh shader / meshlet path. This plan must work with current indexed mesh path and later benefit from GPU-driven work.
- Artistic day-night/time-of-day overhaul. Sun direction remains the existing environment input.

## Hard Requirements

These are non-negotiable implementation constraints. A task that violates them is not accepted even if it looks visually better.

| ID | Requirement |
|----|-------------|
| SHD-R1 | Do not describe the existing single-map path as CSM. CSM requires at least two cascades, shader split selection, and per-cascade matrix data. |
| SHD-R2 | Every quality change must have a debug visualization or numeric metric before final tuning. |
| SHD-R3 | Shadow caster submission must not use pre-LOD geometry after Track B. |
| SHD-R4 | CSM must be optically stable: per-cascade texel snapping is required before enabling by default. |
| SHD-R5 | Bias must be expressed in cascade/world-texel terms. Fixed magic values can remain only as fallback defaults with comments. |
| SHD-R6 | Contact-soft must not be mandatory for acceptable shadow quality. Base CSM shadows must be readable with contact-soft disabled. |
| SHD-R7 | Any full-resolution shadow compute pass must report GPU time and be toggleable. |
| SHD-R8 | Forward lit and deferred lit paths must remain visually and contractually consistent. |
| SHD-R9 | Validation layers must stay clean when shadows are toggled on/off at runtime. |
| SHD-R10 | `Config/engine.stress.json` stays smoke-friendly; expensive shadow profiles must not silently enter stress CI. |

## Target Runtime Contract

| Layer | Rule |
|-------|------|
| Shadow map storage | Directional shadow owns either a 2D array texture (`sampler2DArrayShadow`) or atlas slices; array is preferred for v1 clarity. |
| Cascade count | Default 4 cascades for quality profile; allow 1/2/3/4 by config and debug UI. |
| Split space | Select cascade by positive view-space distance from primary camera. Store split end distances in `Gpu_LightingGlobals`. |
| Cascade fit | Each cascade fits the corresponding camera frustum slice in light space, expanded by caster/receiver padding. No full-scene XY fit for near cascades. |
| Stability | Each cascade ortho XY is snapped to its own shadow texel size. Matrix must be stable under sub-texel camera motion. |
| Caster cull | Per cascade, submit only objects that can cast into that cascade receiver volume, with conservative padding along light direction. |
| Caster LOD | Shadow caster list uses shadow-aware LOD selected after extract; it must never default to pre-LOD source meshes. |
| Bias | Runtime depth bias and shader normal offset are per cascade, derived from cascade texel world size and slope/normal terms. |
| Filtering | Base PCF is cascade-aware. Kernel radius may vary by cascade but must be deterministic/stable. |
| Fallback | Single-map path may remain as `cascadeCount=1` compatibility mode, but must share the new data structures where practical. |
| Contact-soft | Disabled or half-res by default until profiled. It may refine shadows but must not hide CSM/bias defects. |

## Dependency Graph

```mermaid
flowchart TB
  A1[SHD-A1 instrumentation]
  A2[SHD-A2 current-path safety]
  B1[SHD-B1 shadow LOD list]
  B2[SHD-B2 CPU caster cull]
  C1[SHD-C1 CSM contracts]
  C2[SHD-C2 CSM resources/pass]
  C3[SHD-C3 shader cascade sampling]
  D1[SHD-D1 bias model]
  D2[SHD-D2 filter/fade polish]
  E1[SHD-E1 contact-soft cost control]
  F1[SHD-F1 GPU-driven shadow record]
  G1[SHD-G1 gates/docs]

  A1 --> A2
  A1 --> B1
  B1 --> B2
  B2 --> C2
  C1 --> C2
  C2 --> C3
  C3 --> D1
  D1 --> D2
  A1 --> E1
  B2 --> F1
  C2 --> F1
  D2 --> G1
  E1 --> G1
```

**Parallel OK:** A1 can run with C1 design work. E1 can run after A1 without waiting for CSM. F1 should wait until B2/C2 semantics are stable.

---

## Track A — Baseline Measurement And Current-Path Safety (P0)

**Why first:** Without metrics, CSM may hide but not solve performance regressions. Current single-map path also needs stabilization so later work has a known baseline.

### SHD-A1 — Shadow profiler counters + debug views

**Problem:** Shadow cost and texel density are currently inferred manually. There is no authoritative per-frame output for shadow draw count, triangle count, map coverage, world units per texel, contact-soft GPU cost, or cascade selection.

**Touch:**

- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.{h,cpp}` — pass stats output.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.{h,cpp}` — draw/triangle count hooks.
- `VulkanDesktop/RenderCore/Vk_ShadowAoSoftPass.cpp` and `Gfx/PostEffect/Gfx_ShadowAoSoftPass.*` — contact-soft dispatch stats.
- `VulkanDesktop/Gfx/Gfx_FramePlan.h`, `Vk_HybridFrameExecutor.cpp`, `Vk_ScenePasses.cpp` — frame stat plumbing if needed.
- `VulkanDesktop/App/DebugOverlay.cpp`, `Util/Util_RenderDebugPanel.*`, `Util/Util_LightingPanel.*` — visible metrics and toggles.
- `VulkanDesktop/Shader/DeferredLighting.frag` — debug views for cascade/texel density once CSM lands; single-map density view can land first.

**Steps:**

1. Add `Gfx_ShadowFrameStats` or extend existing frame stats with: `shadowDrawCalls`, `shadowIndexCount`, `shadowCasterCount`, `shadowMapSize`, `shadowCascadeCount`, `shadowWorldTexelSizeMin/Max`, `shadowPassEnabled`, `contactSoftEnabled`, `contactSoftDispatchPixels`.
2. Add one-shot log on scene load and whenever sun/shadow config changes: scene shadow bounds, ortho width/height, estimated world units per texel.
3. Add DebugOverlay section showing current shadow metrics every frame or averaged over 0.5 s.
4. Add debug view `ShadowTexelDensity`: map world units per shadow texel to heat color. Before CSM, display the single-map value globally.
5. Add debug view `ShadowRaw`: current visibility before contact-soft. Keep existing shadow map debug view if present.
6. If GPU timestamp infrastructure already exists, add shadow pass/contact-soft GPU time. If not, add CPU-visible counters now and open a follow-up for timestamps.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| A1-V1 | With shadows enabled, overlay shows non-zero shadow draw count and index count. |
| A1-V2 | Toggling contact-soft changes contact-soft stats independently from shadow pass stats. |
| A1-V3 | Debug view can show shadow raw visibility without requiring contact-soft. |
| A1-V4 | `Verify-CI.ps1` exit 0; validation clean under 120-frame smoke with shadows on/off. |

**Risk:** Debug views may add shader branches. Keep them behind existing debug view mode and do not change lit output when disabled.

---

### SHD-A2 — Single-map path guardrails before CSM

**Problem:** Current single-map path uses full-scene fit, fixed bias, and border behavior. It will remain as fallback and must not keep producing misleading defects while CSM work proceeds.

**Touch:**

- `VulkanDesktop/Gfx/Lighting/Gfx_LightingMath.h` — extracted reusable ortho snap and texel-size helpers.
- `VulkanDesktop/Shader/PbrShadow.glsl` — explicit bounds handling.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.cpp` — sampler/bias contract comments.
- `VulkanDesktop/RenderContract/Gpu_LightingGlobals.h` — document new/old fields carefully.

**Steps:**

1. Extract helper `Gfx_ComputeShadowWorldTexelSize(orthoWidth, orthoHeight, mapSize)`.
2. Add explicit shadow projection validity in `PbrShadow.glsl`: if UV outside `[0,1]` or compare depth outside valid range, return lit. Do not rely only on border color.
3. Preserve reverse-Z compare semantics. Do not change compare op without updating all comments/tests.
4. Add a small receiver normal-offset function stub that is disabled by default until Track D has per-cascade parameters. This keeps shader integration shape stable without changing visuals prematurely.
5. Add tests for projection depth mapping if existing GfxTests cover lighting math.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| A2-V1 | Out-of-shadow-frustum samples are explicitly lit in shader code. |
| A2-V2 | Existing single-map visual output does not regress except edge artifacts becoming safer/lit. |
| A2-V3 | GfxTests/Verify-CI green. |

**Risk:** Explicit bounds may reveal areas previously accidentally shadowed by border behavior. This is intended; document screenshots if noticeable.

---

## Track B — Shadow Caster Submission Hardening (P0/P1)

**Why:** CSM without caster culling can multiply draw cost. Caster submission must be bounded before CSM becomes default.

### SHD-B1 — Shadow-aware draw extract and LOD

**Problem:** Shadow caster pass currently copies `myUnculledOpaque` before view cull and before LOD application. That causes excessive draw count and high-detail shadow geometry even when main view uses lower LOD.

**Touch:**

- `VulkanDesktop/Gfx/Gfx_FrameDrawStream.{h,cpp}` — shadow caster extraction order and data model.
- `VulkanDesktop/Gfx/Gfx_RenderPacket.{h,cpp}` — packet carries shadow-aware draw list.
- `VulkanDesktop/Gfx/Culling/Gfx_DrawCullSort.*` — optional reusable cull helper.
- `VulkanDesktop/Gfx/Scene/Gfx_SceneSoA.*` — only if a `castsShadow` flag is added here.
- `VulkanDesktop/RenderCore/Vk_FrameDrawPrep.cpp` — instance slab sizing must include new shadow list accurately.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — CPU extract/LOD tests.

**Steps:**

1. Introduce a separate shadow extract result: `myShadowCasters` instead of reusing `myUnculledOpaque` semantics.
2. Apply LOD before building shadow caster batches. If LOD is disabled globally, keep current mesh IDs but preserve the new data path.
3. Add `Gfx_ShadowCasterPolicy` with initial fields: `enabled`, `maxDistance`, `allowTinyCasters`, `forceMainViewLodForShadow`. Keep defaults matching current visuals except LOD usage.
4. Do not do per-cascade cull in this task. Only ensure the shadow list is post-LOD and policy-filtered.
5. Keep sorting/batching deterministic using existing opaque sort rules.
6. Add one overlay counter: pre-policy opaque count vs final shadow caster count.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| B1-V1 | `myShadowCasterPass` no longer comes directly from pre-LOD `myUnculledOpaque`. |
| B1-V2 | With LOD enabled, shadow mesh IDs reflect LOD policy. |
| B1-V3 | Shadow draw count is <= active opaque draw count after policy filtering. |
| B1-V4 | GfxTests cover that shadow extract is post-LOD. |

**Risk:** Shadow silhouette may change if lower LOD differs strongly. Default can choose main-view LOD for v1; later add shadow-specific LOD bias.

---

### SHD-B2 — CPU conservative shadow caster culling

**Problem:** Shadow pass draws objects that cannot affect visible receivers. This is the largest immediate performance leak.

**Touch:**

- `VulkanDesktop/Gfx/Culling/Gfx_Bounds.*` — light-space AABB helpers and frustum-slice bounds.
- `VulkanDesktop/Gfx/Lighting/Gfx_LightingMath.h` — shared cascade/frustum fit math.
- `VulkanDesktop/Gfx/Gfx_FrameDrawStream.*` or new `Gfx/Shadow/Gfx_ShadowCasterCull.*` — cull implementation.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — conservative cull tests.

**Steps:**

1. Add helper to compute camera frustum slice corners from inverse view-proj or camera view/proj parameters.
2. For single-map fallback, define a receiver range from camera near to `shadowMaxDistance` instead of full-scene XY whenever `shadowUseCameraFit` is enabled. Keep full-scene mode available for comparison.
3. For each candidate object bounds, transform bounds to light space and test against the receiver light-space XY range plus padding and light-depth caster range.
4. Padding rule: at least `2 * worldTexelSize` in XY plus configurable caster extrusion along light direction. Do not tune with unexplained constants.
5. Add tiny-caster rejection based on projected shadow texel coverage: if light-space bounds project to less than `minCasterTexels` in both axes and object is farther than near threshold, skip.
6. Keep culling conservative. False positives are acceptable; false negatives are not.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| B2-V1 | On large scenes, shadow caster count can drop below active opaque count with cull enabled. |
| B2-V2 | Debug overlay reports culled caster count and tiny-caster count. |
| B2-V3 | Unit tests include: inside receiver volume kept, outside XY rejected, light-depth conservative padding kept, tiny caster rejected only when threshold allows. |
| B2-V4 | Manual Sponza/Bistro sweep shows no obvious missing near shadows at default padding. |

**Risk:** Conservative light-space cull can miss long off-screen casters if depth extrusion is too tight. Start with generous extrusion, then tune after metrics.

---

## Track C — Real CSM Implementation (P1 Mainline)

**Why:** This is the quality unlock. Near-field quality cannot be fixed by filtering a single full-scene map.

### SHD-C1 — CSM data contract and config surface

**Problem:** Current contracts store a single matrix and a single shadow map size. Shaders and descriptors cannot express cascades.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_LightingGlobals.h` — cascade matrices/splits/params.
- `VulkanDesktop/Gfx/Lighting/Gfx_LightingGlobals.h` — builder.
- `VulkanDesktop/Gfx/Lighting/Gfx_LightingMath.h` — split/fitting data structures.
- `VulkanDesktop/Util/Util_EngineConfig*`, `Util_TuningPrefs.*`, `Util_LightingPanel.*` — config/debug UI.
- `Config/engine*.json`, `Config/user-tuning.json` policy as needed.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — contract tests.

**Target struct shape:**

```cpp
constexpr uint32_t kGfxMaxShadowCascades = 4;

struct Gpu_ShadowCascadeGlobals {
    alignas(16) glm::mat4 myLightViewProj[kGfxMaxShadowCascades];
    alignas(16) glm::vec4 myCascadeSplits;      // view-space end distance per cascade
    alignas(16) glm::vec4 myCascadeTexelSize;   // world units per texel per cascade
    alignas(16) glm::vec4 myCascadeBiasScale;   // normal/slope/constant scale per cascade or packed policy
    alignas(16) glm::vec4 myShadowParams;       // x SSR, y specOcc, z compare active, w cascade count
};
```

The exact packing may differ, but it must satisfy shader alignment and tests. Keep old `myShadowParams.x/y` meanings if consumers still use them.

**Steps:**

1. Define `kGfxMaxShadowCascades = 4` in a shared render contract header. Do not hardcode `4` throughout shaders and C++.
2. Replace or extend `Gpu_LightingGlobals` to carry matrix array, split distances, texel sizes, bias parameters, and active cascade count.
3. Add config fields: `shadowMode` (`single`, `csm`), `shadowCascadeCount`, `shadowMapSize`, `shadowMaxDistance`, `shadowSplitLambda`, `shadowDebugFreeze`, `shadowUseStableFit`.
4. Defaults: stress remains cheap; normal engine config can keep CSM disabled until C2/C3/D pass acceptance. Final default is decided in Track G.
5. UI must display active mode and cascade count clearly. If mode is `single`, label it single-map, not CSM.
6. Add compile-time/static assertions for UBO size/alignment.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C1-V1 | C++ and shader contract document the same cascade count and field meanings. |
| C1-V2 | `cascadeCount=1` behaves as single-map compatibility mode. |
| C1-V3 | Config parse rejects or clamps invalid cascade count outside `[1,4]`. |
| C1-V4 | GfxTests validate split monotonicity and UBO packing assumptions where possible. |

**Risk:** UBO layout drift between C++ and GLSL. Keep mirrored comments and static_assert sizes; prefer vec4-aligned fields only.

---

### SHD-C2 — CSM resources and shadow pass recording

**Problem:** Shadow pass owns one depth texture, render pass, framebuffer, and records one draw list. CSM needs one layer/slice per cascade and per-cascade view-proj/depth bias.

**Touch:**

- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.{h,cpp}` — resource state, array texture/atlas framebuffers, record loop.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.{h,cpp}` — resource creation shell, layout transitions, descriptor exposure.
- `VulkanDesktop/RenderCore/Vk_DescriptorSystem.cpp`, `Vk_DeferredLightingPass.cpp` — descriptor type changes if using array sampler.
- `VulkanDesktop/RenderCore/Vk_FrameUniformUploader.cpp` — upload all cascade globals.
- `VulkanDesktop/Shader/ShadowMap.vert` — matrix per pass remains push constant for v1; no shader array required in depth pass.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — math/record smoke tests where possible.

**Resource decision:** Prefer a depth **2D array** with one layer per cascade. Each cascade has a framebuffer view into one array layer. This avoids atlas border padding problems in v1. Atlas can be a later optimization.

**Steps:**

1. Change shadow pass state from one `myDepth/myFramebuffer` to `myDepthArray` plus `myCascadeFramebuffers[kGfxMaxShadowCascades]` or equivalent Rhi texture-layer view abstraction.
2. If Rhi lacks texture array/layer view support, add the smallest required Rhi surface first. Do not leak Vulkan types into Gfx public headers.
3. Build per-cascade setup: split range -> frustum slice corners -> light view -> light-space bounds -> ortho -> texel snap -> matrix/texel size/depth range.
4. Record cascades in order near-to-far. For v1, loop cascades and call the same draw record path per cascade with per-cascade caster list.
5. Clear each cascade layer every frame when active. Inactive layers may remain undefined but must not be sampled because shader clamps to active count.
6. Track depth layout for the full array resource consistently. Barriers must cover all active layers.
7. Update descriptors to bind the array shadow map. If descriptor type changes, update forward/deferred/bindless parity paths together.
8. Add `shadowDebugFreeze`: when enabled, freeze cascade matrices and caster sets to inspect stability without camera updates.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C2-V1 | RenderDoc shows one depth array or equivalent slices with active cascade count layers. |
| C2-V2 | Each cascade layer receives depth; near layer is not identical to far layer unless scene is degenerate. |
| C2-V3 | `cascadeCount=1` uses the same path or a documented compatibility branch. |
| C2-V4 | Validation layers clean for runtime toggles `single <-> csm`, `1 <-> 4 cascades`, resize, and sun below horizon. |

**Risk:** Rhi texture array support may require foundation work. If blocked, use multiple depth textures temporarily but keep shader/contract abstracted as cascades so later array migration is mechanical.

---

### SHD-C3 — Shader cascade selection and sampling parity

**Problem:** Shaders sample one matrix and one `sampler2DShadow`. Deferred, forward, bindless, debug, and contact-soft pack paths must all select cascades consistently.

**Touch:**

- `VulkanDesktop/Shader/PbrShadow.glsl` — cascade selection and sampling.
- `VulkanDesktop/Shader/DeferredLighting.frag` — debug modes and lighting call.
- `VulkanDesktop/Shader/TriangleFrag_Lit.frag`, `TriangleFrag_Lit_Bindless.frag`, `LightingBindings.glsl` — forward parity.
- `VulkanDesktop/Shader/ShadowAoPack.comp` — contact-soft path reads same cascade contract.
- `VulkanDesktop/RenderCore/Vk_DescriptorSystem.cpp`, `Vk_DeferredLightingPass.cpp` — descriptor layout changes.
- Shader compile scripts/project entries if generated SPIR-V is checked in.

**Steps:**

1. Add `Pbr_SelectShadowCascade(viewDepth, splits, cascadeCount)` returning cascade index. Use positive camera view distance, not non-linear depth buffer value.
2. Add `Pbr_ShadowVisibilityCsm(shadowMapArray, globals, worldPos, viewDepth, normal, shadowOptions)`.
3. Use selected cascade matrix to project world position. Sample array layer using selected cascade index.
4. Add cascade transition fade band: blend current and next cascade over configurable fraction or absolute distance near split end. Keep it disabled until base selection works, then enable in D2.
5. Preserve `shadowParams.z < 0.5 -> 1.0` early out for sun below horizon/disabled shadows.
6. Add debug mode `CascadeIndex`: false-color cascade index. This is mandatory before default CSM enable.
7. Update contact-soft pack to call the same CSM function; do not duplicate selection logic.
8. Rebuild generated SPIR-V through the existing shader build path.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| C3-V1 | Deferred and forward paths produce matching cascade selection for the same world position/view depth. |
| C3-V2 | Cascade debug view shows near/far bands moving with camera depth as expected. |
| C3-V3 | No shader has an independent hardcoded cascade split selection implementation outside `PbrShadow.glsl` or shared include. |
| C3-V4 | Generated SPIR-V updated and `Verify-CI.ps1` green. |

**Risk:** View-depth reconstruction differences between forward and deferred. Pass or reconstruct a consistent linear view distance; test both paths.

---

## Track D — Bias, Filtering, And Stability (P1 Quality Gate)

**Why:** CSM alone improves density but does not solve acne/ripples without a per-cascade bias model and stable filtering.

### SHD-D1 — Per-cascade bias and normal offset

**Problem:** Fixed bias cannot work across different cascade scales and surface slopes.

**Touch:**

- `VulkanDesktop/Gfx/Lighting/Gfx_LightingMath.h` — bias parameter computation.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.cpp` — dynamic depth bias per cascade.
- `VulkanDesktop/Shader/PbrShadow.glsl` — normal offset / receiver bias.
- `VulkanDesktop/Shader/DeferredLighting.frag`, forward shaders — pass normal to shadow function where needed.
- `VulkanDesktop/Util/Util_LightingPanel.cpp` — tuning display/sliders behind debug section.

**Bias model v1:**

| Term | Where | Formula shape |
|------|-------|---------------|
| Raster constant bias | shadow depth pass | `constantBias = baseConstant * texelWorldSize * cascadeScale` converted to API depth-bias units by calibrated helper |
| Raster slope bias | shadow depth pass | `slopeBias = baseSlope * slopeScalePerCascade` |
| Normal offset | sampling shader | `worldPos += normal * normalBiasTexels * texelWorldSize * (1 - saturate(dot(N, L)))` |
| Clamp | both | upper bounds per cascade to avoid peter-panning |

The exact Vulkan depth-bias unit conversion must be documented after testing. If backend uses implementation-specific depth bias units, keep raster bias conservative and rely more on shader normal offset.

**Steps:**

1. Add per-cascade `texelWorldSize` to globals and debug overlay.
2. Add shader normal offset disabled by default, then tune with small values per cascade.
3. Replace fixed `-1.4/-1.7` with a helper that can reproduce old values when `cascadeCount=1 && legacyBias=true`.
4. Add debug UI for `normalBiasTexels`, `slopeBiasScale`, `constantBiasScale`, `maxBiasWorldUnits`.
5. Tune on Sponza first, then Bistro. Record recommended defaults in comments/config.
6. Add a debug visualization for bias amount or at least display active values per cascade.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| D1-V1 | Acne/ripple reduction is visible on large planar surfaces without obvious detached shadows in near cascade. |
| D1-V2 | Bias values scale with cascade texel size and are visible in overlay. |
| D1-V3 | `legacyBias` or `cascadeCount=1` can reproduce old behavior for bisect/debug. |
| D1-V4 | No shader call to shadow visibility omits normal unless it deliberately passes a safe fallback normal. |

**Risk:** Too much normal offset causes light leaks at contact points. Keep contact-soft disabled during base tuning to avoid hiding leaks.

---

### SHD-D2 — Cascade filtering, split fade, and stability polish

**Problem:** Without split fade and stable kernel rules, cascades can show seams, popping, or noisy transitions.

**Touch:**

- `VulkanDesktop/Shader/PbrShadow.glsl` — cascade fade and filter radius.
- `VulkanDesktop/Gfx/Lighting/Gfx_LightingMath.h` — split/fade parameters.
- `VulkanDesktop/Util/Util_LightingPanel.cpp` — quality controls.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — split/fade math tests.

**Steps:**

1. Add deterministic PCF radius per cascade: near cascade smaller/sharper, far cascade slightly larger. Start with `1,1,2,2` texel radius or keep 3x3 for all until seams are solved.
2. Add split fade band. During fade, sample both current and next cascade and blend visibility. Keep fade band small enough to avoid double-filtered blur.
3. Ensure UV bounds check applies per cascade before sample. If current cascade is invalid during fade, use the valid cascade only.
4. Test stable texel snapping by moving camera slowly. Cascade debug bands may move with depth; shadow texture projection should not shimmer under sub-texel motion.
5. Add optional `shadowDebugFreezeCascades` to compare moving camera with frozen light matrices.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| D2-V1 | Cascade seams are not visible in normal lit view on Sponza default path. |
| D2-V2 | Cascade debug view clearly shows fade regions when enabled. |
| D2-V3 | Slow camera strafe does not produce obvious shadow swimming on static surfaces. |
| D2-V4 | Shader code has one shared fade implementation used by deferred/forward/contact-soft. |

**Risk:** Sampling two cascades in fade regions increases cost. Keep fade band narrow and profile.

---

## Track E — Contact-Soft Cost Control (P1 Performance)

**Why:** Contact-soft currently adds full-resolution shadow visibility computation and two full-resolution blur dispatches. It can mask CSM quality problems and consume large GPU time.

### SHD-E1 — Make contact-soft optional, measured, and reduced-resolution

**Problem:** `myContactSoftEnabled` defaults to true and the pass runs full-resolution when enabled. It should not be required for base shadow quality.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_AoSettings.h` — defaults and comments.
- `VulkanDesktop/Gfx/PostEffect/Gfx_ShadowAoSoftPass.{h,cpp}` — image scale, dispatch size, upsample strategy.
- `VulkanDesktop/RenderCore/Vk_ShadowAoSoftPass.cpp` — descriptors/extents/recreate.
- `VulkanDesktop/Shader/ShadowAoPack.comp`, `ShadowAoBlur.comp`, `DeferredLighting.frag` — scaled UV/up-sample.
- `VulkanDesktop/Util/Util_LightingPanel.cpp`, `Util_TuningPrefs.cpp` — config/UI.

**Steps:**

1. Change default policy: base CSM quality must be evaluated with contact-soft disabled. Whether default runtime remains enabled is decided after profiling.
2. Add `contactSoftScale` config: `1.0`, `0.5`, `0.25`; default candidate `0.5` when enabled.
3. Resize soft ping/pong to scaled extent. Pack samples G-buffer at full-res UV but writes scaled pixel grid.
4. Deferred lighting samples contact map with linear filtering and depth-aware fallback. If depth mismatch is too large, use raw CSM visibility instead of blurred contact value.
5. Add a cheap mode: blur AO only, do not blur shadow. This helps isolate costs.
6. Add overlay GPU/dispatch stats from Track A.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| E1-V1 | Contact-soft can be disabled with no validation/layout errors. |
| E1-V2 | At `contactSoftScale=0.5`, dispatch pixel count is about 25% of full-res. |
| E1-V3 | Deferred output uses base CSM shadow when contact-soft disabled. |
| E1-V4 | Contact-soft no longer hides broken CSM in acceptance screenshots; base and contact-soft captures are both recorded. |

**Risk:** Half-res contact map may halo at depth edges. Use conservative depth rejection and fallback to raw shadow near discontinuities.

---

## Track F — GPU-Driven / Indirect Shadow Path (P2 Performance)

**Why:** CPU conservative culling should land first. After semantics are stable, move shadow recording toward existing GPU cull/indirect infrastructure.

**Detailed prerequisite plan:** [`shadow-indirectgpu-prereqs_Plan.md`](shadow-indirectgpu-prereqs_Plan.md).

**2026-08-05 assessment:** This track is worth landing, but only in layers. `indirectCpu` is worthwhile after the shadow vertex path stops depending on per-draw dynamic UBO offsets; it can reduce repeated CPU draw recording across 4 cascades and reuse the engine's existing indexed-indirect command contract. `indirectGpu` is also worthwhile for large scenes, but it is a later step because it needs shadow-specific GPU compaction, per-cascade/group counters, and indirect-count/barrier support. Do not attempt `indirectGpu` before `indirectCpu` has visual parity.

**Current blocker:** `Shader/ShadowMap.vert` reads object transforms through a per-draw dynamic UBO descriptor:

```glsl
layout(set = 0, binding = 0) uniform ObjectData {
    mat4 model;
    uint materialIndex;
} objectData;
```

`vkCmdDrawIndexedIndirect` cannot change dynamic descriptor offsets per indirect command. A correct shadow indirect path must first move shadow object transforms to a GPU-visible object table and select the object by `firstInstance` or an equivalent draw/object index.

### F Value Decision

| Path | Worth landing? | Reason | Earliest safe target |
|------|----------------|--------|----------------------|
| Direct bind-cache baseline | Yes, already useful | Reduces redundant VB/IB/object binds without changing shader contract | Track E/F stopgap |
| `indirectCpu` | Yes | Cuts CPU draw command work and enables mesh-grouped replays across cascades | After shadow object SSBO parity |
| `indirectGpu` shared caster compact | Conditional yes | Useful for Bistro/large scenes after CPU path proves bottleneck remains | After indirect-count/barrier support |
| `indirectGpu` per-cascade compact | Yes, later | Best long-term perf because each cascade uses its own caster set | After shared GPU compact is stable |

**Do not land:** A fake indirect path that still binds a different dynamic UBO offset per draw and calls `DrawIndexedIndirect(..., drawCount=1)` for each draw. That keeps the CPU bottleneck and does not solve the object transform contract.

### SHD-F1a — Shadow object table parity

**Problem:** Shadow indirect cannot safely express per-draw transforms while `ShadowMap.vert` depends on dynamic UBO offsets.

**Touch:**

- `VulkanDesktop/RenderContract/Gpu_ShadowObjectData.h` or similar — std430 shadow object struct.
- `VulkanDesktop/Shader/ShadowMap.vert` — object transform lookup from SSBO/table.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.{h,cpp}` — descriptor layout/pipeline variant for object-table path.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.{h,cpp}` — per-frame object table population and descriptor update.
- `VulkanDesktop/RenderCore/Vk_FrameData.h` — per-frame shadow object buffer and mapped pointer.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — struct size and first-instance/object-index tests.

**Contract:** Prefer `firstInstance` as the object-table index for shadow draws. It is available in `Gpu_DrawIndirectCommand` and does not require relying on `gl_DrawID` feature behavior.

```glsl
struct ShadowObjectData {
    mat4 model;
};

layout(set = 0, binding = 0) readonly buffer ShadowObjects {
    ShadowObjectData objects[];
};

void main() {
    const uint objectIndex = gl_InstanceIndex;
    const vec4 worldPosition = objects[objectIndex].model * vec4(inPosition, 1.0);
    gl_Position = pc.lightViewProj * worldPosition;
}
```

**Steps:**

1. Add a std430-compatible `Gpu_ShadowObjectData` containing at least `mat4 model` and any required padding.
2. Allocate per-frame shadow object buffers sized to the maximum shadow caster count used by the direct path.
3. Populate a dense shadow object table from `Gfx_PassDrawPacket myShadowCasterPass` after Track B cull/LOD.
4. Change the direct shadow fallback to draw with `firstInstance = shadowObjectIndex` instead of binding per-draw dynamic UBO offsets.
5. Keep the old dynamic-UBO shadow path behind a temporary debug fallback until object-table parity is proven.
6. Validate that direct object-table output matches current direct dynamic-UBO output on Sponza/Bistro.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F1a-V1 | Shadow direct path can render without per-draw dynamic UBO offsets. |
| F1a-V2 | Visual parity with previous direct path on Sponza/Bistro. |
| F1a-V3 | `firstInstance`/`gl_InstanceIndex` object lookup is covered by a test or a minimal render smoke. |
| F1a-V4 | Validation clean for shadow toggles, resize, and 1-4 cascades. |

**Risk:** `gl_InstanceIndex` semantics must be verified with `instanceCount=1` and non-zero `firstInstance`. If backend/shader behavior is ambiguous, use a tiny shader smoke or fall back to `gl_DrawID` only after feature checks.

---

### SHD-F1b — CPU-built mesh-grouped indirect shadow path

**Problem:** Shadow pass records one direct draw per caster and repeatedly binds vertex/index buffers and object descriptors. This becomes worse with multiple cascades.

**Depends:** SHD-F1a object table parity. Existing RHI `CommandListDrawIndexedIndirect` and `Gpu_DrawIndirectCommand` are already present.

**Touch:**

- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.{h,cpp}` — indirect record variant.
- `VulkanDesktop/RenderCore/Vk_FrameDrawPrep.cpp` — shadow indirect buffer prep/offsets.
- `VulkanDesktop/RenderCore/Vk_FrameData.h` — per-frame shadow indirect buffers if separate from main opaque.
- `VulkanDesktop/Gfx/Gfx_RenderPacket.*` — expose mesh-group ranges or draw-group metadata if needed.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — CPU/GPU cull parity where possible.

**Steps:**

1. Add `shadowRecordMode = direct | indirectCpu | indirectGpu` config/debug UI. Only `direct` and `indirectCpu` are functional in this task.
2. Define a shadow indirect command stream using `Gpu_DrawIndirectCommand` (`sizeof == 20`). `firstInstance` must be the shadow object table index from F1a.
3. Build indirect commands on CPU from the post-LOD/post-cull shadow caster list.
4. Group commands by mesh vertex/index buffer. Do not attempt one global indirect call unless the engine has a merged geometry buffer.
5. Record each cascade by iterating mesh groups: bind VB/IB once, bind shadow object table once, call `DrawIndexedIndirect` with that group's command range.
6. Keep direct object-table fallback available for visual diff and bisection.
7. Add stats: record mode, mesh group count, indirect command count, commands per cascade, and shadow object count.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F1-V1 | `indirectCpu` path produces visual parity with direct path. |
| F1-V2 | CPU command recording time or draw command count improves measurably on Bistro. |
| F1-V3 | Validation clean for all record modes. |
| F1-V4 | Direct fallback remains available for debugging until Track G closes. |
| F1-V5 | No per-draw dynamic descriptor offset binds remain in `indirectCpu` shadow recording. |
| F1-V6 | Shadow overlay reports indirect group/command counts. |

**Risk:** This does not reduce the number of cascade replays; it reduces CPU API work inside each replay. If mesh grouping is poor, gains may be modest. Use stats to decide whether F1c/F1d are justified.

---

### SHD-F1c — RHI indirect-count and barrier support

**Problem:** `indirectGpu` needs GPU-generated draw counts. Without indirect-count support, CPU readback or fixed max scans would erase most GPU-cull benefits.

**Touch:**

- `VulkanDesktop/Rhi/Rhi_CommandList.h` and Vulkan backend — `CommandListDrawIndexedIndirectCount` wrapper.
- `VulkanDesktop/Rhi/Rhi_Enums.h` — ensure `DrawIndirect`, `IndirectCommandRead`, `ShaderWrite`, and counter-buffer access mapping are correct.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp` — command recording and barrier mapping tests.

**Steps:**

1. Add RHI API for indexed indirect count, mapping to `vkCmdDrawIndexedIndirectCount` when available.
2. Add feature detection/fallback policy. If unsupported, `indirectGpu` must be disabled rather than silently using readback.
3. Add buffer barrier helpers for compute write -> indirect command/count read.
4. Add tests for command-list recording and access/stage mappings.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F1c-V1 | RHI exposes `DrawIndexedIndirectCount` or a fail-closed unsupported status. |
| F1c-V2 | Validation clean for compute-write to indirect-read barriers. |
| F1c-V3 | Unsupported devices/configs automatically fall back to `indirectCpu` or direct. |

**Risk:** Indirect-count support may vary by Vulkan version/extension. Keep the feature gate explicit in UI/stats.

---

### SHD-F1d — Shared GPU shadow compact

**Problem:** CPU culling still submits the same caster set to all cascades. GPU compaction can reduce CPU work and prepare for per-cascade culling.

**Depends:** SHD-F1b and SHD-F1c.

**Touch:**

- New `VulkanDesktop/Shader/ShadowCull.comp` or similar.
- `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.*` — GPU indirect resources and record mode integration.
- `VulkanDesktop/RenderCore/Vk_ShadowMapPass.*` — candidate buffer upload, dispatch, barriers, draw indirect count.
- `VulkanDesktop/RenderCore/Vk_GpuCull.cpp` / `Gfx/Culling/Gfx_GpuCull.*` — reuse patterns, not necessarily the same buffers.
- `VulkanDesktop/RenderCore/Vk_FrameData.h` — shadow candidate, indirect, count, and object buffers.

**Steps:**

1. Build a GPU candidate buffer from Track B shadow casters. Include bounds, mesh/group id, object index, and indirect template fields.
2. Add a compute shader that filters candidates conservatively against the current shadow receiver volume and writes compacted mesh-group indirect commands plus counts.
3. Use `DrawIndexedIndirectCount` per mesh group for the shared caster set.
4. Insert compute-write -> indirect-read and compute-write -> vertex-shader-read barriers.
5. Add stats: candidates, GPU kept count, rejected count, group counts, dispatch size, fallback reason.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F1d-V1 | `indirectGpu` shared compact path matches `indirectCpu` visually. |
| F1d-V2 | No CPU readback is used for draw counts. |
| F1d-V3 | GPU kept/rejected counts are visible in overlay. |
| F1d-V4 | Unsupported feature path falls back cleanly. |

**Risk:** GPU compaction complexity can exceed benefits if CPU shadow caster count is already low. Only continue to F1e if Bistro metrics show meaningful remaining shadow cost.

---

### SHD-F1e — Per-cascade GPU shadow compact

**Problem:** Shared caster sets still replay unnecessary casters in every cascade. Per-cascade compaction is the real long-term CSM performance target.

**Depends:** SHD-F1d.

**Steps:**

1. Extend candidate cull shader to test each caster against each cascade's light-space receiver volume.
2. Emit per-cascade, per-mesh-group indirect command ranges and count buffers.
3. Record atlas cascades using that cascade's command ranges only.
4. Keep conservative depth/light extrusion padding to prevent missing off-screen casters.
5. Add debug view/stats for per-cascade caster count and rejected count.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| F1e-V1 | Per-cascade GPU compact matches shared compact visually in Sponza/Bistro. |
| F1e-V2 | Far cascades submit fewer commands/indices than the shared caster set on large scenes. |
| F1e-V3 | Missing-shadow regressions are not visible in the manual validation matrix. |
| F1e-V4 | Direct and `indirectCpu` fallbacks remain available. |

**Risk:** False negatives create missing shadows. Use generous padding first and optimize only after visual parity.

---

## Track G — Defaults, Gates, And Documentation (P0 Closeout)

**Why:** Shadow quality/performance tends to regress silently. Closeout must lock config defaults, CI profile, docs, and screenshots.

### SHD-G1 — Ship gates and default profile

**Touch:**

- `Config/engine.json`, `Config/engine.bistro.json`, `Config/engine.benchmark.json`, `Config/engine.stress.json`.
- `Docs/EngineArchitecture.md`, `Docs/Active-Plan.md` if S13 status changes.
- `Docs/SprintOutcomeValidation.md` if adding new manual validation checklist.
- `VulkanDesktop/GfxTests/GfxTests_Main.cpp`.

**Steps:**

1. Decide default shipping profile after metrics:
   - CI/stress: shadows off or `cascadeCount=1`, contact-soft off.
   - Default dev scene: CSM on with 3 or 4 cascades if performance target met.
   - Bistro benchmark: CSM on, contact-soft off by default unless measured acceptable.
2. Add `Shadow Validation` checklist to docs: Sponza static, Sponza camera strafe, Bistro wide shot, Bistro close shot, sun below horizon, resize, runtime toggle.
3. Add tests for split monotonicity, cascade count clamp, shadow bounds/cull conservativeness, and single-map compatibility.
4. Update architecture docs: current shadow system = CSM directional shadow map; record texture type, compare convention, bias convention, and contact-soft role.
5. Archive or supersede older notes that call shadow map single 2048 only, but keep historical docs intact.

**Acceptance:**

| ID | Criterion |
|----|-----------|
| G1-V1 | `Verify-CI.ps1` exit 0. |
| G1-V2 | `Verify-Smoke.ps1` or equivalent smoke passes with validation clean. |
| G1-V3 | Manual Sponza/Bistro checklist captured in progress notes with before/after metrics. |
| G1-V4 | No active UI/doc label incorrectly calls single-map fallback CSM. |
| G1-V5 | Default profile meets target: enabling shadows must not cause a 5x FPS drop on the benchmark machine/scene used for acceptance. |

**Risk:** Default CSM may still be too expensive on low-end hardware. Keep quality tiers and make stress config cheap.

---

## Quality Tiers

Use these named tiers to avoid ad-hoc tuning drift.

| Tier | Mode | Cascades | Map size | Max distance | Contact-soft | Intended use |
|------|------|----------|----------|--------------|--------------|--------------|
| `Off` | none | 0 | 0 | 0 | off | CI/min perf |
| `SingleCompat` | single | 1 | 2048 | scene/camera fit | off | bisect, old parity |
| `Low` | csm | 2 | 1024 or 1536 | 80-120m | off | low-end/dev laptop |
| `Medium` | csm | 3 | 2048 | 120-180m | off or half-res | default candidate |
| `High` | csm | 4 | 2048 or 3072 | 200m+ | half-res optional | Bistro/visual captures |
| `UltraDebug` | csm | 4 | 4096 if supported | scene dependent | selectable | diagnostics only |

Do not tune random per-config numbers outside these tiers unless the plan is updated.

## Split And Fit Defaults

Initial defaults for testing, not final art values:

| Parameter | Candidate | Rule |
|-----------|-----------|------|
| `shadowCascadeCount` | 4 for High, 3 for Medium | Clamp `[1,4]` |
| `shadowMaxDistance` | 160m Medium, 220m High | Beyond max distance fade to lit |
| `shadowSplitLambda` | 0.75 | Practical split blend between uniform/log |
| Near fade | none | Do not fade near contact shadows |
| Far fade | last 10% of max distance | Fade shadow to lit to avoid hard cutoff |
| Cascade fade | 5%-10% of cascade range | Enable only after base selection is correct |
| Ortho padding | `max(2 texels, caster margin)` | Must be expressed in world units |

## Manual Validation Matrix

| Case | Scene/config | Camera/action | Required result |
|------|--------------|---------------|-----------------|
| M1 | Sponza default | Static wide view | No large planar ripple; direct shadows readable |
| M2 | Sponza default | Slow strafe + pan | No obvious shadow swimming; no cascade pop in lit view |
| M3 | Sponza default | Cascade debug | Cascade bands match view depth and fade zones |
| M4 | Bistro config | Close street-level view | Near contact shadows significantly sharper than single-map baseline |
| M5 | Bistro config | Wide exterior view | Far cascade stable; no full-scene texel shimmer dominating |
| M6 | Any | Toggle shadows on/off | No validation errors, no stale descriptor/layout crash |
| M7 | Any | Toggle contact-soft on/off | Base CSM remains acceptable; contact-soft cost visible in overlay |
| M8 | Any | Sun below horizon | Shadow compare disabled; no inverted shadow chaos |
| M9 | Any | Resize repeatedly | No validation errors; shadow resources recreated safely |
| M10 | Forward/bindless path | Same camera as deferred | Shadow selection and visibility parity within expected material differences |

## Automated Verification

- `powershell -File Scripts/Verify-CI.ps1` must pass for every track.
- Run shader generation/build step whenever any `VulkanDesktop/Shader/*` file changes; commit generated SPIR-V if that is the repository convention for the touched shader.
- GfxTests additions required:
  - Split distances are strictly increasing and end at `shadowMaxDistance`.
  - Cascade count clamps to `[1,4]`.
  - Frustum-slice corners are stable for unchanged camera inputs.
  - Texel snapping changes ortho origin only in whole texel increments.
  - Shadow caster cull is conservative for objects intersecting receiver volume.
  - Single-map compatibility mode still returns one valid matrix and active count one.

## Regression Blockers

A change must not merge if any of these are true:

| Blocker | Description |
|---------|-------------|
| B-R1 | Validation layer reports descriptor/layout/image layout errors when toggling shadows/contact-soft. |
| B-R2 | `cascadeCount=1` fallback is broken or impossible to select. |
| B-R3 | Forward and deferred paths use different cascade split logic. |
| B-R4 | Contact-soft is required to hide unacceptable base CSM acne/seams. |
| B-R5 | Shadow caster path uses pre-LOD mesh IDs after SHD-B1 is complete. |
| B-R6 | Bistro or Sponza shows obvious missing caster shadows caused by non-conservative culling. |
| B-R7 | Default profile causes the same class of 5x FPS drop without documented opt-in. |

## Touch Index

Primary files expected to change across the epic:

| Area | Files |
|------|-------|
| Shadow pass | `VulkanDesktop/Gfx/Shadow/Gfx_ShadowMapPass.{h,cpp}`, `VulkanDesktop/RenderCore/Vk_ShadowMapPass.{h,cpp}`, `VulkanDesktop/Shader/ShadowMap.vert` |
| Lighting contract | `VulkanDesktop/RenderContract/Gpu_LightingGlobals.h`, `VulkanDesktop/Gfx/Lighting/Gfx_LightingGlobals.h`, `VulkanDesktop/Gfx/Lighting/Gfx_LightingMath.h` |
| Shaders | `VulkanDesktop/Shader/PbrShadow.glsl`, `DeferredLighting.frag`, `LightingBindings.glsl`, `TriangleFrag_Lit*.frag`, `ShadowAoPack.comp`, `ShadowAoBlur.comp` |
| Draw extraction/cull | `VulkanDesktop/Gfx/Gfx_FrameDrawStream.*`, `Gfx_RenderPacket.*`, `Gfx/Culling/Gfx_Bounds.*`, `Gfx/Culling/Gfx_DrawCullSort.*`, `RenderCore/Vk_FrameDrawPrep.cpp` |
| Descriptors | `VulkanDesktop/RenderCore/Vk_DescriptorSystem.cpp`, `Vk_DeferredLightingPass.cpp`, `Vk_FrameData.h` |
| Contact-soft | `VulkanDesktop/Gfx/PostEffect/Gfx_ShadowAoSoftPass.*`, `VulkanDesktop/RenderCore/Vk_ShadowAoSoftPass.cpp`, `RenderContract/Gpu_AoSettings.h` |
| Config/UI | `Config/engine*.json`, `VulkanDesktop/Util/Util_EngineConfig*`, `Util_TuningPrefs.*`, `Util_LightingPanel.*`, `Util_RenderDebugPanel.*`, `App/DebugOverlay.cpp` |
| Tests/docs | `VulkanDesktop/GfxTests/GfxTests_Main.cpp`, `Docs/EngineArchitecture.md`, `Docs/SprintOutcomeValidation.md` |

## Landing Order

Recommended PR/task sequence:

1. `SHD-A1` metrics/debug overlay.
2. `SHD-A2` single-map guardrails.
3. `SHD-B1` post-LOD shadow caster list.
4. `SHD-B2` conservative CPU caster cull.
5. `SHD-C1` CSM contract/config with `cascadeCount=1` default.
6. `SHD-C2` CSM resources and multi-cascade depth pass behind disabled-by-default config.
7. `SHD-C3` shader cascade selection/debug view.
8. `SHD-D1` per-cascade bias/normal offset tuning.
9. `SHD-D2` cascade fade/filter/stability polish.
10. `SHD-E1` contact-soft scale/default/cost control.
11. `SHD-F1` indirect/GPU-driven shadow path if metrics still require it.
12. `SHD-G1` defaults/docs/gates closeout.

Do not skip from A directly to CSM default-on. The intended quality and performance gains depend on measurement, caster LOD, and culling first.

## Definition Of Done

The epic is complete when:

- Real CSM is implemented and visible in cascade debug mode.
- Near-field shadows are materially sharper than the single-map baseline in Sponza and Bistro.
- Planar surfaces do not show obvious ripple/acne under default bias settings.
- Shadow caster draw/triangle count is bounded and visible in overlay.
- Contact-soft is optional, measured, and no longer a prerequisite for acceptable shadows.
- Runtime toggles, resize, and sun-below-horizon cases are validation-clean.
- Docs and UI labels accurately distinguish single-map fallback from CSM.
- CI and manual validation matrix are green.
