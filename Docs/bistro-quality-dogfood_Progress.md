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

1. **Manual Bistro dogfood** (user): foliage cutout, TAA rest, cascade tint, SSR matte vs metal, `--ddgi`
2. Commit when user asks (include all drifted `Shader_Generated/*.spv` + reflection JSON)
3. On accept: close Plan → archive Progress; stub Wishlist S13 / Active-Plan as needed
