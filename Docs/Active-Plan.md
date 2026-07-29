# Active Plan — SiriusEngine / VulkanDesktop

**Only open `[ ]` / queue / gates.** Detail tasks: [`Wishlist.md`](Wishlist.md).  
**Doc map:** `.cursor/rules/docs-roadmap-arch-sync.mdc` · **History:** [`Archived-Plan.md`](Archived-Plan.md) · **Policies:** [`EngineArchitecture.md`](EngineArchitecture.md)

Done → Archived-Plan stub; no `[x]` here.

**Pivot (2026-07):** Render-first. **S10 / G3 MeshImport complete** → **S11** particles → water → CSM → terrain → hair → scale/geometry.

---

## Queue (execution order)

| # | Sprint | Focus | Blocked by | Unlocks |
|---|--------|--------|------------|---------|
| **1** | **S11** | **GPU particles** | Depth + FG ✓ | Soft FX / emitters |
| **2** | **S12** | **Water** | Transparent ✓, SSR ✓; S9 ✓ | Reflections / refraction |
| **3** | **S13** | Cascaded shadows | S5 ✓ | Outdoor; **S14** terrain |
| **4** | **S14** | **Terrain** | S13 CSM preferred | Large outdoor scenes |
| **5** | **S15** | **Hair / fur** | G-buffer ✓; S9 ✓ | Strand/card look; early aniso |
| **6** | **S16** | Occlusion cull + compaction | S6 Hi-Z ✓, S3 cull ✓ | Dense scenes |
| **7** | **S17** | Meshlets | **G3** ✓ | S18 |
| **8** | **S18** | Mesh shader + GPU mesh | S17 | Full GPU-driven path |
| **9** | **S19** | Advanced materials + decals | G-buffer ✓ | Clearcoat / transmission / decals |
| **10** | **S20** | Volumetrics + cinematic post | S7 ✓, **G5** ✓ | Mood / DOF / MB |
| — | **S21** | Render lab + RHI WSI *(parallel)* | — | Measurement / WSI |
| — | **P-Sim** | Physics / anim / AI *(parallel)* | **G2** ✓ | Slice interactivity |

**Default benchmark:** `Data/Scenes/sponza_imported.json` (MeshImport blobs; `setup.ps1`). Prefer `Data/Scenes/bistro.json` + `Config/engine.bistro.json` after local ORCA import (`setup.ps1 -BistroSourceZip …` or `Scripts/Fetch-BistroOrca.ps1` + `Generate-BistroScene.ps1`). **CI smoke:** `stress.json` (unchanged).

---

## Dependency graph

```mermaid
flowchart TB
  S9done[S9 Temporal / G5 — done]
  S10[S10 Content pipeline]
  G3{G3 MeshImport}
  S11[S11 GPU particles]
  S12[S12 Water]
  S13[S13 CSM]
  S14[S14 Terrain]
  S15[S15 Hair / fur]
  S16[S16 Occlusion]
  S17[S17 Meshlets]
  S18[S18 Mesh shader + GPU mesh]
  S19[S19 Materials + decals]
  S20[S20 Volumetrics + cinematic]
  OwnDone[gfx-rhi-ownership — done]
  S21[S21 Lab + RHI]

  OwnDone -.->|done| S10
  S9done --> S12
  S9done --> S15
  S9done --> S20
  S10 --> G3
  S10 -.->|rich scenes| S11
  S10 -.->|rich scenes| S12
  S10 -.->|rich scenes| S14
  DepthFG[Depth + FG — done] --> S11
  TransSSR[Transparent + SSR — done] --> S12
  S5done[S5 shadow — done] --> S13 --> S14
  GBdone[G-buffer — done] --> S15
  GBdone --> S19
  S6done[S6 Hi-Z — done] --> S16
  S3done[S3 GPU cull — done] --> S16
  G3 --> S17 --> S18
  S7done[S7 Post — done] --> S20
  S13 -.-> S20
```

**Next:** **S11** GPU particles. Meshlets unlocked by **G3** ✓ (S17).

**Parallel OK:** S11 ∥ S13; S16 ∥ S15; S21 lab ∥ anything; P-Sim ∥ anything.

---

## Gates

| Gate | Criteria | Unlocks |
|------|----------|---------|
| **G0** ✓ | `Verify-CI.ps1` green | Merges |
| **G1** ✓ | CPU vs GPU cull parity | (historical) |
| **G2** ✓ | P4 vertical slice v0 | P-Sim |
| **G3** ✓ | [`content-pipeline_Plan.md`](Archived/plans/content-pipeline_Plan.md) §A MeshImport v0 + `sponza_imported.json`; Bistro via `setup.ps1 -BistroSourceZip` (DDS) | **S17** meshlets; preferred dogfood for S11–S15 |
| **G4** ✓ | Stage 2 hybrid acceptance | (historical) |
| **G5** ✓ | S9: MV + TAA v0.5; shared temporal consumers; stress smoke green | Prefer before S12 polish / S20 |

Pass topology: [`EngineArchitecture.md`](EngineArchitecture.md) §7.

---

## Hardening index (open only)

| # | Landing | Where | Plan |
|---|---------|-------|------|
| 18 | Bindless layout codegen | S21 | shader-bindless-policy maint |
| 41 | WSI maintenance1 | **S21** | vulkan-rhi-hardening §RHI-D |

**Bindless maint:** [`shader-bindless-policy_Plan.md`](Archived/plans/shader-bindless-policy_Plan.md) before changing scene passes / bindless / lit shaders.

**Validation:** [`SprintOutcomeValidation.md`](SprintOutcomeValidation.md).

---

## Closed (pointer)

S0–S8, G4, RHI-E4, P0–P4 → [`Archived-Plan.md`](Archived-Plan.md) · [`Archived/plans/`](Archived/plans/)
