# Renderer quality progress

Plan: [renderer-quality_Plan.md](renderer-quality_Plan.md).

## Closeout — 2026-09-13

- **Baseline:** repaired stale shadow state, duplicate declarations, obsolete descriptor adoption,
  and the missing RHI array-layer view implementation; restored a buildable Sponza default.
- **Visual fixes:** reproduced missing shadows, then corrected off-center projection Y translation,
  camera rotation, deferred cascade direction and caster depth coverage. Added matching batch/bindless
  MASK shadows, safe array layouts and persisted 1–4 cascade controls.
- **Post:** added Bloom soft knee, extraction from TAA-resolved HDR and consistent composite exposure;
  moved descriptor updates ahead of recording. Regenerated the pre-existing stale TAA binary.
- **GPU culling:** corrected counter transfer usage, indirect access masks and multi-view reset ordering.
- **Tooling:** opt-in PNG GPU readback, isolated tuning profiles, procedural fixtures, image regression
  script and working-tree shader regeneration checks. Capture stalls the GPU only when requested.
- **CI:** `powershell -File Scripts/Verify-CI.ps1 -ShaderDriftWorkingTree` → exit 0;
  Debug x64 build, format, GfxTests and shader regeneration passed (`Logs/renderer_final_ci.txt`).
- **Smoke:** `powershell -File Scripts/Verify-Smoke.ps1` → exit 0; Sponza CPU/GPU runs passed
  (`Logs/renderer_smoke.txt`).
- **Images:** `powershell -File Scripts/Verify-RendererQuality.ps1` → exit 0; all 10 cases enabled
  Vulkan validation with no ERROR (`Logs/renderer_quality_test.txt`, `Logs/RendererQuality/summary.txt`).
  MASK shadow pixels=10,966 vs opaque=21,945; batch/bindless and CPU/GPU image MAE=0;
  CSM 1/2/4, TAA/Bloom and zero exposure passed. Captures: `Logs/RendererQuality/*.png`.
- **Scene checks:** Sponza PNG inspected; validation enabled, exit 0. Stress with IBL/AO/SSR/DDGI/
  TAA/Bloom and GPU culling exited 0 without ERROR; existing camera framing limits visual acceptance.
- **Limits:** Bistro assets absent; dynamic temporal stability, import/material correctness,
  broad hardware coverage and production readiness remain open. See [RendererStatus](../../RendererStatus.md).
- **Deviations:** added CSM math and GPU-cull synchronization fixes after image/validation failures
  exposed them; used portable Sponza for scene acceptance instead of unavailable Bistro.
