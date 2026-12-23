# Progress: bistro-quality-dogfood

**Plan:** [`bistro-quality-dogfood_Plan.md`](bistro-quality-dogfood_Plan.md)  
**Status:** Open

## 2026-07-31 — kickoff

- **Spec confirmed:** local default bistro; CI/Verify-Smoke stay sponza/stress; priority W1→W2→W3(CSM)→W4→W5; multi-agent OK on disjoint files.
- **Finding (W1):** Bistro glTF foliage is `alphaMode: OPAQUE` despite cutout in baseColor DDS; GBuffer sampled `.rgb` only — no discard. Forward lit discarded on `material.alpha` only (ignored texture A).
- **Files:** Plan + Progress + README Active now.
- **Verification:** N/A (docs)

## 2026-07-31 — W0 local default bistro

- **Files:** `Config/engine.json`, `Gfx_SceneDesc.h` (`kGfxDefaultSceneLogicalPath`), `Util_EngineConfigCli.cpp`, `Docs/CLI.md`, `Data/Scenes/README.md`, `Data/ASSETS.md`, `Active-Plan.md`
- **CI:** `Scripts/Verify-Smoke.ps1` still forces `sponza.json` (unchanged).
- **Verification:** pending Verify-CI with W1

## 2026-07-31 — W1 Alpha MASK

- **Shaders:** `GBuffer.frag`, `GBufferFrag_Bindless.frag`, `TriangleFrag_Lit.frag`, `TriangleFrag_Lit_Bindless.frag` — sample RGBA; `opacity = tex.a * mat.alpha * baseColor.a`; MASK discard at 0.5.
- **MeshImport:** foliage name heuristic (exclude trunk/glass/metal/pavement/cobble/pot).
- **Content patch (local):** 9 materials → `mask` in `bistro.json`.
- **Follow-up:** ShadowMap still no alpha clip (solid leaf shadows).
- **Verification:** MSBuild + shader compile OK; GfxTests OK; Verify-Smoke (sponza) exit 0. Verify-CI shader-drift fails until regenerated `.spv` are committed.

## 2026-07-31 — W2 TAA

- **Shader (`TaaResolve.comp`):** static-frame variance gamma relax (1.75× widen below 1.5px deadzone); Karis-weighted 3×3 current filter before blend; 3×3 max-length MV dilation; static sharpen floor 0.15× (was 0.2×).
- **Defaults:** `myTaaSharpen` 0.35 → 0.22 (`Gpu_PostSettings.h`); ImGui tooltips updated (`Util_PostProcessPanel.cpp`).
- **Verification:** `CompileShader_Glslc.bat` exit 0 (`TaaResolve.spv` OK); `Verify-CI.ps1` exit 1 — shader drift (regenerated `.spv` including TaaResolve not committed; MSBuild Debug|x64 OK). Manual Bistro rest-camera check pending.

## 2026-07-31 — W3 CSM research ([CSM research](126b717f-9593-4f90-ba9d-cddd26d0faba))

- **Verdict:** Single-cascade Khronos path is solid (2048² D32, reverse-Z, 3×3 PCF, texel snap) but fits **entire opaque AABB** — Bistro exterior banding = resolution/extent, not clip-Z bugs.
- **v0 design:** 4 cascades, practical λ splits, **`sampler2DArrayShadow`** (extend `Rhi::TextureDesc.myArrayLayers`), extend `Gpu_LightingGlobals` → `mat4[4]` + `cascadeSplits`, cascade select in `PbrShadow.glsl`.
- **Single-owner set:** `Gfx_LightingMath`, `Gpu_LightingGlobals`, `PbrShadow.glsl`, `Gfx_ShadowMapPass`, `Vk_ShadowMapPass`, LightingBindings / DeferredLighting / DescriptorSystem / FrameUniformUploader / ShadowAoPack.
- **Do not touch during W3:** TAA, SSR, DDGI, MeshImport.
- **Verification:** N/A (read-only)

## 2026-07-31 — W3 CSM v0

- **RHI:** `TextureDesc.myArrayLayers`; `CreateArrayImageView` / `DeviceCreateTextureArrayLayerView`; 2D_ARRAY depth attachment.
- **Contract:** `Gpu_LightingGlobals` → `lightViewProj[4]` + `cascadeSplits` (304 B); `sampler2DArrayShadow` on forward/deferred/ShadowAoPack.
- **Math:** `Gfx_ComputeCsmSetup` — practical λ (default 0.65), camera frustum slices, scene-clamped tight ortho, texel snap; Khronos bias (-1.4/-1.7).
- **Pass:** per-cascade layer render + upload; primary camera lens extracted from proj in `RecordDraw`.
- **ImGui:** cascade count 1–4, λ, debug tint (`Util_LightingPanel`).
- **Map size:** **2048²/layer** preferred; **1024²×4** fallback if VRAM/create fails.
- **Verification:** MSBuild Debug|x64 exit 0; `GfxTests.exe` exit 0 (`TestCsmSetup`); shader compile exit 0; Verify-CI exit 1 — shader drift (`.spv`/reflection not committed; includes W1/W2 drift). G0-validation / manual Bistro pending.
- **Parent re-check:** GfxTests exit 0; Verify-Smoke (sponza, SkipGpuCull) exit 0 after [CSM implement](7200875a-a613-497b-8b1d-a8e03fc1a421).

## 2026-07-31 — W4 SSR false-reflection gating

- **Shaders:** `SsrCommon.glsl` — edge fade, smoothstep roughness weight, dielectric/metallic attenuation, thickness confidence, hit-normal reject; `SsrTrace.comp` — multiplicative confidence chain (source + hit), sky/miss reject, temporal history unchanged.
- **Push constants:** extended `TracePush` with `gates` vec4 (edge margin, roughness fade start, dielectric scale, min confidence); 240 → 256 B.
- **Defaults (`Gpu_LightingGlobals.h`):** `mySsrMaxRoughness` 0.35→0.28, `mySsrThickness` 0.05→0.04, `mySsrHistoryDepthReject` 0.15→0.12; new tunables edge fade / roughness fade start / dielectric scale / min confidence.
- **ImGui:** new SSR gate sliders in `Util_LightingPanel.cpp`.
- **Verification:** `CompileShader_Glslc.bat` exit 0 (`SsrTrace.spv` OK); MSBuild Debug|x64 exit 0; `GfxTests.exe` exit 0; Verify-CI exit 1 — shader drift (`.spv` including SsrTrace not committed; includes W1/W2/W3 drift). Manual Bistro SSR check pending.
- **Follow-up:** parent persisted new SSR gate fields in `Util_TuningPrefs.cpp`.

## 2026-07-31 — W5 DDGI Bistro washout

- **Root cause:** (1) Sponza-sized probe volume (20×20×8 @ origin) missed most Bistro exterior → clamp-to-edge sampling produced flat color blocks; (2) staggered updates left most atlas texels uninitialized (garbage/white); (3) deferred path added full ambient-tinted DDGI on top of IBL diffuse without intensity / kD·albedo weighting → white wash.
- **Volume:** `MaybeAutoFitDdgiVolume` in `Vk_DeferredLightingPass` fits center/extents to opaque scene AABB (+10% pad) on scene load or DDGI enable; history reset + full probe refresh on fit.
- **Atlas:** force full-grid probe update (disable stagger, budget=total) when history invalid / volume changed — no more partial uninitialized atlas.
- **Sampling (`DeferredLighting.frag`):** exterior smoothstep fade (no hard clamp); apply `ddgiIntensity`; multiply by `kD*albedo` to match diffuse BRDF.
- **Probe bake (`DdgiProbeUpdate.comp`):** lower irradiance scale (0.35× intensity, softer fallback); maxDistance scales with volume diagonal.
- **Defaults (`Gpu_LightingGlobals.h`):** `myDdgiIntensity` 1.0 → **0.35**.
- **Verification:** MSBuild Debug|x64 exit 0; `GfxTests.exe` exit 0; shader compile exit 0; Verify-CI exit 1 — shader drift (`.spv` including DDGI/Deferred not committed; includes prior W1–W4 drift). Manual Bistro `--ddgi` check pending.
- **Parent re-check:** GfxTests exit 0; sponza `--ddgi --smoke-seconds 4` exit 0 after [DDGI fix](5cba349e-de11-4f19-b1d4-b323747fee4d).

## 2026-07-31 — hotfix: CSM no-shadow + FPS + SSR layering

- **Root cause (no shadow):** `Gfx_ExtractPerspectiveLensFromProj` swapped OpenGL near/far → cascade slices collapsed (~far≈near); CSM covered empty depth. Now use fly-camera `myNear/myFar/myFov/myAspect` via `Vk_PrimaryCameraState`; extract formula corrected + GfxTests.
- **FPS:** each cascade re-drew all Bistro casters; added light-clip AABB cull per draw (`Gfx_BoundsOverlapsLightClip`).
- **SSR layers:** `Ssr_TraceHiZ` adds 4-iter binary refine after first hit to reduce fixed-step banding.
- **Verification:** MSBuild Debug|x64 exit 0; GfxTests exit 0 (lens extract near/far); Verify-Smoke exit 0.

## 2026-07-31 — CSM default tier + TAA rest harden

- **CSM defaults:** `myCascadeCount` 4→**2**; `kMapSizePreferred` 2048→**1024** (fallback 512). Dogfood cost ~¼ of prior 4×2048 path.
- **TAA:** root cause for residual rest jitter — GBuffer MV includes Halton frame delta, so static classify never fully engaged. Store `myPrevJitterPixel`; push `jitterDeltaPx`; classify with `length(mv*texSize - jitterDelta)`. Stronger static path (gamma×2.5, currW×0.35, sharpen off). Defaults blend 0.93 / γ 1.5 / sharpen 0.1.
- **Boundary fixes (pre-commit):** last CSM slice always uses far (count 2/3); clamp setup count to allocated array layers; TAA `min(currW,0.45)` (avoid undefined clamp lo>hi); Catmull-Rom ±2px edge reject; restore accidental `sponza.json` camera edit.
- **Verification:** shader compile OK; GfxTests dual-cascade case added.

W0–W5 implementation landed. Epic stays **Open** until manual Bistro dogfood + optional archive.

| WS | Topic | Code |
|----|--------|------|
| W0 | Default bistro (CI sponza) | ✓ |
| W1 | Alpha MASK foliage | ✓ |
| W2 | TAA residual jitter | ✓ |
| W3 | CSM v0 (S13 early) | ✓ |
| W4 | SSR gates | ✓ |
| W5 | DDGI washout | ✓ |

## Next

1. **Bistro dogfood defects:** 2026-09-16 actual captures exposed TAA rest instability, gated/broken SSR and incomplete material/light import; see audit below.
2. Commit when user asks (include all drifted `Shader_Generated/*.spv` + reflection JSON)
3. On accept: close Plan → archive Progress; stub Wishlist S13 / Active-Plan as needed

## 2026-09-16 — actual Bistro resource/visual/performance audit

- Downloaded official ORCA archive; imported standard Interior (1,046,609 triangles) and Exterior
  (2,832,120), generated combined scene, verified runtime strict asset loading. Fixed importer
  PowerShell stdout contamination and corrected obstructed/outdoor spawn cameras.
- Completed 46 scripted validation captures plus probe/default-spawn checks, with normal shutdown
  and no ERROR. Batch/bindless and CPU/GPU outputs match exactly at the tested views.
- **W2 remains open:** deterministic exterior TAA frames 120/121 differ by MAE 4.1455; 20.54% of
  pixels change >6/255. Same-frame repeats and no-TAA consecutive frames match exactly.
- **W4 remains open:** exterior materials all import with roughness 0.301511 / metallic 0.4;
  default SSR cutoff 0.28 rejects every material. Diagnostic 0.8 cutoff reveals false reflections.
- **W5 limited acceptance:** no washout, but DDGI adds only a small ambient contribution; full GI
  quality is unproven. ORM/normal/emissive/lights/glass import are still content debt.
- 40 Release performance runs, 34,760 measured samples after warmup; RTX 4090 / Ryzen 7800X3D,
  1080p, validation off. Combined baseline P50 5.52–5.77 ms across three longer runs. Shadow
  submission is the principal tested cost; GPU cull does not improve throughput here.
- Fixed perf export before-counter-reset timing and added CPU work/present/fence fields (schema 2).
  Release CI and tests passed; final Debug CI result is recorded in `Logs/bistro_final_ci.txt`.
- Report, screenshots, commands and limitations: [BistroAudit-2026-09-16.md](BistroAudit-2026-09-16.md).
  Epic stays open; completion of the audit is not visual acceptance of the renderer.

## 2026-09-18 — six-item completion and independent DDGI acceptance

- Standard Bistro material pipeline verified against all 202 source FBX materials and original
  DDS companions; normal/ORM/emission/alpha/double-sided/color space now reach batch/bindless,
  forward and deferred. Unused constant-zero ORCA AO is neutral, not interpreted as darkness.
- W2 static exterior TAA MAE 4.1455→0.07590; deterministic camera pan captures inspected.
- W4 SSR mirror/red-green radiance, matte rejection and moving-camera gates pass; geometry
  history is paired with HDR, base-depth confirmation rejects coarse false hits.
- Spatial batches retain transparent/transform/LOD compatibility. Combined entities 3653→1457,
  counted draws about 9353→3196, CSM CPU record about 2.063→0.692 ms at two cascades.
- W5 **not accepted as GI**: receiver radiance change for red/green emitter is exactly zero;
  ray visibility/distance moments absent. Bootstrap/staggered stability passes. Fixed reset
  ordering, re-enable reset and double intensity; true radiance/visibility remain algorithm work.
- Debug/Release CI, Sponza CPU/GPU smoke and renderer image regression pass. Four Bistro and
  21 fixture captures under synchronization validation have no ERROR after fixing shared-depth
  reuse and UI LOAD dependencies. No commit made.
- Report: [BistroCompletion-2026-09-18.md](BistroCompletion-2026-09-18.md).
  Epic remains open for genuine GI/analytic-light import and expanded dynamic/hardware acceptance.

## 2026-09-18 — Final portable resource and performance confirmation

- Regenerated all three spatially batched parts from a caller directory outside the repository root.
  Fixed preserved transparent paths and added path existence checks before scene publication.
  Source/batched acceptance preserves 3,878,729 triangles per material and all 260 transparent units.
- Nine additional synchronization-validation images pass; static batching MAE=0 in all parts.
  Glass-only opaque control changes interior output; recommended config also launches and captures
  from Logs with strict resources/four spawn cameras, no ERROR and normal shutdown.
- Latest Release final confirmation has six successful runs / 8,994 samples, monitored external
  3D maximum 8.26%. Combined P50 6.384–6.687→2.192–2.772 ms; draws 9353→3196,
  shadow CPU mean 2.337→0.757 ms. Corrected counter monitoring exits 0.
- Additional 27-run data retain all samples with an explicit partial-monitor flag; earlier game-
  contended measurements remain excluded. Renderer CI/smoke/synchronization proofs are unchanged.
- The bounded six-item implementation/acceptance task is archived; failed DDGI verdict remains
  open algorithm work in this epic. No commit made. Full evidence is in the completion report.


## 2026-09-19 — DDGI world-space refactor (authorized)

Replace the screen-space ambient-tint updater with a portable world-space triangle BVH,
GPU-baked diffuse/emissive materials, directional octahedral irradiance and distance-moment
atlases, immutable prior-frame feedback, and strict staggered ray budgets. Validate against
emitter color changes and blockers, stationary/moving cameras, budgeted convergence,
Vulkan synchronization validation, Release/Debug CI, and Bistro performance captures.
Completed: BVH/material bake, directional irradiance/distance moments, immutable feedback,
strict first-frame budgets, manual-volume persistence, camera-independent history and resize
cache retention. Physical suite: 26 cases / 16 gates passed; lifecycle resize/red-to-green
reload passed (only two BVH builds), synchronization validation has no ERROR. Release/Debug
CI and final Debug CPU/GPU smoke pass; SSR and renderer-quality image gates pass.
Bistro six synchronization captures pass. Locked-camera nine-run 1080p performance has
13,491 samples; default 64-probe DDGI adds about 1.1–1.4 ms to whole-frame P50. Prior drifting
baseline runs were excluded. Source limits and full evidence: [report](DdgiRefactor-2026-09-19.md).
DDGI refactor scope is complete; the parent epic remains open for analytic lights,
fast dynamic BVH/material updates, relocation and wider hardware/content coverage.


### Closeout — DDGI scope (2026-09-19)
- Outcome: world-space radiance/visibility, strict budgets and stable resource/history lifecycle implemented.
- Verification: final Release/Debug CI, Debug CPU/GPU smoke, physical/lifecycle/synchronization gates pass;
  Bistro captures and locked-camera nine-run performance accepted. [Evidence](DdgiRefactor-2026-09-19.md).
- Deviation: software BVH fallback; frequent geometry/material edits still rebuild and hardware RT is future work.
- Parent quality epic remains open for the remaining lighting/content/platform work.


## 2026-09-19 — User-visible shadow and DDGI failures reproduced
- **Evidence:** `Logs/ShadowDdgiUsability/before/`: actual saved tuning, DDGI on/off and GI-only captures. GI-only is nearly black in the main Bistro interior view.
- **Findings:** moving/clamped CSM footprints defeat world texel stability; PCF lacks receiver-plane correction; deferred comparisons consume RGBA16F positions; DDGI omits sun intensity and sky and uses a sparse scene-wide volume.
- **Work:** stable CSM footprint/world grid + overlap; full-precision depth reconstruction; traced sky replaces diffuse IBL in initialized coverage; dense local auto-fit; readable DDGI function boundaries and comments. Verification in progress.
