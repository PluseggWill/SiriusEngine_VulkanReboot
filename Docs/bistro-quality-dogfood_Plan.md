# Plan: bistro-quality-dogfood

**Status:** Open (2026-09-19 — material/TAA/SSR/batching and world-space DDGI radiance/visibility verified; analytic lights and broader dynamic/hardware coverage remain)
**Parent:** [`Active-Plan.md`](Active-Plan.md) · pulls **S13 CSM** early from [`Wishlist.md`](Wishlist.md)  
**Progress:** [`bistro-quality-dogfood_Progress.md`](bistro-quality-dogfood_Progress.md)

## Problem

Local dogfood moved to Amazon Lumberyard Bistro. Exterior scale, foliage cards, and dense geometry expose quality gaps that Sponza hid:

1. **TAA** — residual sub-pixel shimmer with TAA on (v0.5 Karis path still flickers on high-frequency content).
2. **Shadows** — coarse / banding (“层纹”); single cascade insufficient for Bistro exterior → **CSM in this epic**.
3. **Masked foliage** — leaf/ivy cards show opaque quads (borders). glTF marks foliage `OPAQUE`; baseColor DDS carries cutout alpha; G-buffer never discards.
4. **DDGI** — full-scene washout + solid color blocks when enabled (volume / intensity / atlas sampling mismatch for Bistro AABB).
5. **SSR** — reflections in places that should not reflect (weak roughness / edge / hit confidence gates).

## Confirmed product decisions (2026-07-31)

| Decision | Choice |
|----------|--------|
| Local default scene | `Data/Scenes/bistro.json` (`Config/engine.json` + `kGfxDefaultSceneLogicalPath`) |
| CI / `Verify-Smoke` | **Unchanged** — sponza / stress paths only |
| Priority | **W1 Alpha MASK → W2 TAA → W3 Shadow+CSM → W4 SSR → W5 DDGI** (W0 scene switch first) |
| CSM | **In scope** (absorbs Wishlist S13 acceptance for Bistro exterior) |
| Parallel agents | Allowed on **disjoint file sets**; no two agents edit the same TU |

## Non-goals

- True OIT / multi-layer glass (BLEND still Stage-1 transparent list only).
- Terrain (S14), particles (S11), hair (S15).
- Vendoring Bistro ORCA into git / making CI require Bistro.
- Full PCSS / contact-hardening as a hard gate (PCF + stable cascades first).
- Production DLSS/FSR-style upscalers.

## Touch list (by workstream)

| WS | Focus | Primary files |
|----|--------|----------------|
| **W0** | Default → bistro | `Config/engine.json`, `Gfx_SceneDesc.h`, `Util_EngineConfigCli.cpp`, docs (`Active-Plan`, `CLI.md`, `Data/Scenes/README.md`, `Data/ASSETS.md`) — **not** `Verify-Smoke.ps1` |
| **W1** | Alpha MASK | `GBuffer.frag`, `GBufferFrag_Bindless.frag`, MeshImport alpha heuristic / post-pass, optional `Generate-BistroScene.ps1`, material UBO `alphaCutoff` if needed |
| **W2** | TAA harden | `TaaResolve.comp`, temporal push constants / ImGui defaults |
| **W3** | Shadow + CSM | Shadow map pass, cascade split/matrix upload, deferred/forward shadow sample, lighting DTO + ImGui, debug cascade tint |
| **W4** | SSR gates | `SsrTrace.comp` (+ any Gfx SSR push constants) |
| **W5** | DDGI Bistro | DDGI volume defaults / scene hook, probe update + lighting sample path |

## Ordered steps

### W0 — Local default Bistro (CI untouched)

1. Point `engine.json` + `kGfxDefaultSceneLogicalPath` at `Data/Scenes/bistro.json`.
2. Update CLI help strings / docs; keep `Verify-Smoke.ps1` on `sponza.json`.
3. Active-Plan: default dogfood = bistro; CI smoke note unchanged.

### W1 — Masked foliage (P0)

1. G-buffer (batch + bindless): sample baseColor **RGBA**; if `alphaMode == MASK` and `a < cutoff` → `discard` (match forward lit `0.5` or expose cutoff).
2. Content: Bistro foliage is glTF `OPAQUE` with cutout in DDS — MeshImport (or Generate post-pass) heuristic: name/`doubleSided`/foliage keywords → `alphaMode: mask` (document heuristic).
3. Confirm BC alpha path usable (S10-H BC1 RGBA debt if cutout missing).
4. Manual: Bistro trees/ivy — no solid card borders; Sponza still OK.

### W2 — TAA residual jitter (P1)

Baseline already: Halton, Catmull-Rom history, YCoCg variance clip, velocity blend, static sharpen damp.

Hardening candidates (pick by dogfood, prefer low risk first):

1. Relax static-frame variance gamma / widen AABB when `motionPx < deadzone`.
2. Filter **current** neighborhood before blend (Karis / UE-style).
3. MV dilation (3×3 max length) for thin geometry.
4. Lower default static sharpen further; optional history confidence weight.
5. Verify jitter is applied only to projection and resolve stays display-stable.

Refs: Yang *Survey of Temporal AA*; Karis/UE neighborhood clip in YCoCg.

### W3 — Shadows + CSM (P2 / S13)

1. Audit current single-cascade bias / PCF / resolution on Bistro exterior (layer banding root cause).
2. `csm` design: **3–4** cascades, practical split (λ-log or fixed practical), cascade matrices in lighting UBO/SSBO.
3. Shadow pass: render cascade layers (array or atlas); sample with cascade select + PCF.
4. ImGui: cascade count, split λ, bias, debug tint.
5. Acceptance: near + distant Bistro exterior coverage; cost note in Progress; Wishlist S13 acceptance satisfied for dogfood.

### W4 — SSR false hits (P3)

1. Strengthen roughness fade, screen-edge fade, thickness / hit confidence, sky/miss reject.
2. Avoid reflecting on rough diffuse foliage / asphalt misuse.
3. Manual: wet/metal-ish surfaces keep SSR; matte walls/ground much quieter.

### W5 — DDGI washout (P4)

1. Fit probe volume to Bistro world AABB (or scene JSON override); reset history on volume change.
2. Audit irradiance scale / missing divide / wrong atlas UV → white + solid blocks.
3. Manual: `--ddgi` on Bistro — indirect lift without full white / block artifacts.

## Parallel agent split (disjoint ownership)

| Agent | Owns | Must not touch |
|-------|------|----------------|
| A | W1 shaders + MeshImport heuristic | Shadow, TAA, SSR, DDGI, `engine.json` after W0 lands |
| B | W2 `TaaResolve.comp` + temporal tunables | GBuffer, MeshImport, CSM |
| C | W3 CSM + shadow sample | TAA, SSR, DDGI foliage import |
| D | W4 SSR | CSM, DDGI |
| E | W5 DDGI | SSR, CSM |

Parent agent: W0 + Plan/Progress/docs sync + merge conflicts. Prefer **non-Claude** Task models if spawning workers (repo rule).

## Verification

| Gate | When |
|------|------|
| **Verify-CI** | After each WS that touches C++/shaders |
| **Verify-Smoke** | After W0+ (still sponza); optional local bistro smoke `--config Config/engine.bistro.json` |
| **G0-validation** | W1–W5 pass/barrier/descriptor changes |
| **Manual Bistro** | Checklist per WS in Progress |

## Risks

| Risk | Mitigation |
|------|------------|
| MASK heuristic over-cuts opaque alpha | Keyword list + optional material override; compare before/after |
| CSM UBO size / binding churn | Extend existing shadow contract; update Architecture only if policy changes |
| TAA vs ghosting tradeoff | Expose gamma/sharpen; bias stability on static camera |
| Bistro missing on clean clone | Docs: `setup.ps1 -BistroSourceZip`; CI never depends on it |
| Multi-agent file races | Disjoint table above; serialize shared DTO headers |


## 2026-09-19 — DDGI world-space refactor (authorized)

Replace the screen-space ambient-tint updater with a portable world-space triangle BVH,
GPU-baked diffuse/emissive materials, directional octahedral irradiance and distance-moment
atlases, immutable prior-frame feedback, and strict staggered ray budgets. Validate against
emitter color changes and blockers, stationary/moving cameras, budgeted convergence,
Vulkan synchronization validation, Release/Debug CI, and Bistro performance captures.
DDGI refactor verified and complete; see [acceptance report](DdgiRefactor-2026-09-19.md). Parent epic remains open for analytic-light import and broader dynamic/hardware work.


## 2026-09-19 — Shadow / DDGI usability follow-up

The prior transport fixtures did not establish usable GI with the actual saved Bistro
settings. Reproduce the user-visible failures, stabilize the CSM world texel grid and
receiver comparisons, restore traced sky/sun-intensity transport with correct IBL
composition, and fit a dense stationary local volume. Refactor DDGI production C++
and GLSL into named responsibilities, with whitespace and algorithm/ownership comments.
Validate actual saved settings, shadow-free sloping receivers, adjacent moving frames,
existing physical DDGI and renderer gates, Release/Debug CI, synchronization validation,
and updated frame-time samples. Preserve the user's tuning file.
