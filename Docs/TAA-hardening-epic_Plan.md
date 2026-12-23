# Epic Plan: TAA-hardening

**Status:** Active (2026-08-10)  
**Scope:** Mature temporal anti-aliasing foundation for VulkanDesktop: verified jitter/motion-vector contract, depth-aware reprojection, velocity dilation, history rejection, post-process source ordering, diagnostics, moving-object motion vectors, and reactive-mask follow-ups.  
**Related:** [`Active-Plan.md`](Active-Plan.md) · [`EngineArchitecture.md`](EngineArchitecture.md) · Closed S9 temporal baseline [`Archived/plans/temporal_Plan.md`](Archived/plans/temporal_Plan.md)

## Direction

This epic replaces the earlier stopgap-oriented TAA hardening plan. The goal is not to hide jitter by suppressing projection jitter, disabling TAA for one frame, or hand-tuning deadzones. The goal is to make the temporal contract correct and observable, then add the same categories of rejection and confidence mechanisms used by mature engines and temporal upscalers.

## Sources

- Unreal Engine TSR documentation: temporal accumulation, depth/velocity parallax heuristics, flickering rejection, sample-count/history metadata, and temporal upscaler visualizers.
- Unity HDRP antialiasing documentation: TAA depends on motion vectors and history buffers; fast motion and high contrast require correct MV/rejection.
- AMD FidelityFX FSR2 documentation: temporal upscaling requires jitter offsets, motion vectors, depth, exposure, and reactive/transparency composition masks.
- Khronos Vulkan Samples: Vulkan resource/synchronization best-practice reference, not a dedicated TAA algorithm reference.
- Karis/Epic TAA material: Catmull-Rom history and variance clipping remain valid building blocks, but are not sufficient by themselves.

## Non-goals

- Do not add temporary visual masks such as one-frame unjittered warmup, jitter suppression, or static-only sharpen hacks.
- Do not tune around unknown coordinate errors. Add diagnostics first when convention is uncertain.
- Do not implement full TSR/FSR2 upscaling in this epic.
- Do not solve transparent particles, animated materials, and emissive/reactive content in the first landing slice; track them explicitly.

## Stopgap Removal

| Strategy | Decision | Reason |
|----------|----------|--------|
| One-frame unjittered TAA warmup | Removed / do not reintroduce | Creates an unjittered-to-jittered transition and does not fix reprojection correctness. |
| Current-frame static sharpen gate | Remove from TAA resolve | Mature sharpening should happen in resolve-space or a dedicated RCAS/CAS pass, not by adding jittered current-frame detail back into TAA. |
| Motion deadzone as primary stability tool | Demote | Deadzones can hide small mistakes but cannot replace correct jitter/MV convention, depth rejection, and velocity confidence. |
| Bloom sampling jittered scene color | Fixed as architecture contract | Downstream HDR post effects must consume TAA-resolved HDR when TAA is enabled. |

## Current Gap Table

| ID | Severity | Gap | Current Evidence |
|----|----------|-----|------------------|
| G1 | P0 | No reprojection debug view proving jitter/MV sign and half-pixel convention. | TAA has `jitterDeltaPx`, but no visualizer for raw MV, real motion, or reprojection error. |
| G2 | P0 | TAA has no previous depth history and no depth-based disocclusion rejection. | `TaaResolve.comp` only has scene/history/motion and color variance clip. |
| G3 | P0 | No velocity dilation / closest-depth velocity. | TAA samples `motionVectors` at current UV only. |
| G4 | P1 | TAA resolve has current-frame sharpen. | `TaaResolve.comp` adds unsharp detail from jittered `sceneHdr`. |
| G5 | P1 | Object motion vectors are incomplete. | G-buffer computes current and previous clip from the same current model matrix. |
| G6 | P1 | No reactive / transparency composition mask. | Transparent and emissive content is accumulated as ordinary scene color. |
| G7 | P2 | No history metadata. | No sample count, lock state, depth age, flicker period, or confidence history. |

## Mature Landing Order

1. **TAA-M1: Remove Stopgaps and Establish Stable Post Contract**
   - Keep explicit post source routing: TAA on means bloom and tonemap consume `TaaResolved`.
   - Remove TAA current-frame sharpen from resolve and UI text.
   - Keep jitter always applied when TAA is enabled; do not add warmup suppression.
   - Keep `jitterDeltaPx` only as part of the explicit MV convention, not as a visual bandaid.

2. **TAA-M2: Depth-Aware TAA Reprojection**
   - Add current depth input to TAA resolve.
   - Add ping-pong R32F previous-depth history owned by post/TAA.
   - Write current depth into depth history every TAA resolve.
   - At `prevUv`, compare previous depth history against current depth and reject history on disocclusion.
   - Use a conservative raw-depth threshold first; follow-up replaces this with linear depth using camera near/far.

3. **TAA-M3: Closest-Depth Velocity Dilation**
   - In TAA resolve, choose motion vector from the closest-depth sample in a 3x3 current-depth neighborhood.
   - Use the selected MV for history lookup and de-jittered motion amount.
   - This is the standard first defense against foreground/background velocity mismatch at edges.

4. **TAA-M4: Reprojection Diagnostics**
   - Add debug modes for raw motion pixels, jitter delta, de-jittered motion, depth rejection, history weight, and color clip amount.
   - Add RenderDoc labels with post source names and TAA history readiness.
   - Acceptance requires static camera raw MV matching jitter delta and de-jittered motion near zero.

5. **TAA-M5: Previous Object Transforms**
   - Store previous world transform per entity/object.
   - Upload previous model matrix for G-buffer object data.
   - Generate object MV using current model and previous model.

6. **TAA-M6: Reactive and Transparent Content Contract**
   - Add reactive mask for emissive, transparent, animated material, and reflection-like content.
   - Lower history confidence or bypass accumulation for reactive pixels.
   - Decide which transparent passes happen before or after TAA.

7. **TAA-M7: History Metadata and Sharpening**
   - Add sample count/confidence history if needed after M2-M6.
   - Add resolve-space sharpening or RCAS/CAS as a separate post pass.
   - Do not reintroduce current-frame unsharp inside TAA resolve.

## Acceptance Matrix

| Scenario | Required Result |
|----------|-----------------|
| Static camera, TAA on, bloom off | Raw MV equals jitter delta; de-jittered motion is near zero; no visible camera shake after accumulation. |
| Static camera, TAA on, bloom on | Bloom threshold consumes TAA-resolved HDR; bright highlights do not shimmer at Halton cadence. |
| Foreground/background edge | Closest-depth velocity and depth rejection prevent history bleeding. |
| Camera cut / resize / manual reset | History is invalidated and reseeded without special jitter suppression. |
| Moving object after M5 | MV debug shows object motion with static camera. |
| Transparent/emissive after M6 | Reactive pixels do not over-accumulate stale history. |

## Required Verification

- `VulkanDesktop/Shader/CompileShader_Glslc.bat`
- `powershell -File Scripts/Verify-CI.ps1`
- `powershell -File Scripts/Verify-Smoke.ps1`
- Manual static-camera capture for at least one full 16-sample Halton cycle.
- RenderDoc descriptor check: bloom source is `TaaResolved` when TAA is enabled.

## Immediate Active Slice

- **S10 integration:** Bloom and tonemap use resolved HDR when TAA is enabled. S10 retains optional motion-dependent sharpening; the separate sharpening pass remains a follow-up.
- **Implemented:** `TAA-M2` depth history plus world-position/projection-based previous-depth rejection.
- **Implemented:** shader-side `TAA-M3` closest-depth velocity selection.
- **Implemented:** core `TAA-M4` debug views for raw MV, jitter delta, de-jittered motion, depth rejection, history weight, clip amount, same-frame MV/jitter split, and amplified real-motion error. Debug output writes to a separate `TaaDebug` texture and does not poison TAA history.
- **Next:** validate debug views manually on a static camera. Raw MV should match jitter delta, de-jittered motion should be near zero, and depth rejection should be green on stable surfaces after history warms up.
- **Convention note:** S10 applies jitter proportional to clip `w`, so screen displacement is `+jitterPx`. With `motionVector = currUv - prevUv`, subtract `currJitterPx - prevJitterPx` from pixel motion for fixed-grid color history. Raster depth history uses the raw motion vector.
- Do not continue tuning blend constants until the debug views prove the jitter/MV contract.
