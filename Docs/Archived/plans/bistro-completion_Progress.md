# Bistro completion progress

Plan: [bistro-completion_Plan.md](bistro-completion_Plan.md).

## Closeout — 2026-09-18

- **Outcome:** standard Bistro material import, TAA/SSR fixes and static draw/CSM batching verified;
  DDGI acceptance completed with a failed verdict, not an accepted GI implementation.
- **Materials:** all 202 FBX materials; 202 normals, 200 ORM/15 emission bindings; original factors,
  opacity, double-sided/color-space conventions verified. Unused zero ORCA AO is neutral.
- **TAA/SSR:** exterior static MAE 4.1455→0.07590; camera-pan captures inspected. Mirror receiver
  red/green reflection increment MAE=16.02271, matte MAE=0; moving SSR passes.
- **Geometry:** combined 3653→1457 entities; 3,878,729 triangles preserved per material,
  260 transparent units unchanged. Portable generation and actual recommended config pass.
- **Performance:** latest-build six runs / 8,994 samples, external 3D maximum 8.26%, exit 0:
  1080p P50 6.384–6.687→2.192–2.772 ms; counted draws 9353→3196; CSM CPU 2.337→0.757 ms.
  Evidence: `Logs/BistroCompletion/perf-confirmed-final/`. GPU timestamps remain future work.
- **CI/smoke:** Debug/Release Verify-CI (working-tree drift) and CPU/GPU smoke exit 0;
  logs `bistro-completion-debug-ci.txt`, `bistro-completion-sync-release-ci.txt`, `*-smoke.txt`.
- **Images:** renderer regression exits 0; 60 feature captures, four synchronization-corrected
  Bistro captures, 21 independent fixtures and nine portable captures exit normally without ERROR.
  Static batching/reference MAE=0 in all three parts; glass-only opaque control changes interior.
- **DDGI:** bootstrap/staggered stability passes; emitter receiver response MAE=0, strict acceptance
  exits 1 as expected. Fixed reset/budget ordering, re-enable reset and double intensity;
  genuine radiance/visibility and analytic lights remain in the open quality epic.
- **Deviations:** fixed shared-depth/UI synchronization hazards, PS 5.1 stderr handling and portable
  resource paths found during verification. Game-contended performance excluded; 27-run ancillary
  data retain an explicit partial-counter-monitor flag, followed by the clean final confirmation.
- **Limits:** Wine transmission, broad dynamic/resize/hardware acceptance and real GI remain open.
- **Report:** [BistroCompletion-2026-09-18.md](../../BistroCompletion-2026-09-18.md). No commit requested/made.
