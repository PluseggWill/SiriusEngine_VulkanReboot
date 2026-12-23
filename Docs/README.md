# Docs — SiriusEngine / VulkanDesktop

**Doc map (canonical):** `.cursor/rules/docs-roadmap-arch-sync.mdc`

## Active now

| Field | Value |
|-------|--------|
| **Gate** | **G5** ✓ · **G3** ✓ · **FND** hardens render layers before S10-H · **S10-H** clears all content debt before S11 |
| **Next sprint** | **FND** render-foundation hardening → **S10-H** clear content debt → **S11** particles |
| **WIP task** | FND Track A ✓ + **FND-B1/B2** ✓ + **FND-C1–C3** ✓ + **FND-D1** ✓ + **FND-E1–E4** ✓ → optional E5/B3 or close FND · [`render-foundation-hardening_Progress.md`](render-foundation-hardening_Progress.md) · [`bistro-quality-dogfood_Plan.md`](bistro-quality-dogfood_Plan.md) · [`bistro-quality-dogfood_Progress.md`](bistro-quality-dogfood_Progress.md) |
| **Last closed** | Bistro material/TAA/SSR/submission verified; subsequent world-space DDGI acceptance passed · [DDGI report](DdgiRefactor-2026-09-19.md) · [`bistro-completion_Progress.md`](Archived/plans/bistro-completion_Progress.md) · [report](BistroCompletion-2026-09-18.md) |
| **Track** | **FND** (priority) · **Bistro quality dogfood** (∥ S10-H) · S10-H content debt · S11–S15 VFX/env · S16–S20 scale · **S21** lab ∥ |

*On vibe kickoff/close: update this table only (+ Plan/Progress). Queue/gates stay in Active-Plan.*

---

## Files

| Path | Role |
|------|------|
| [`Active-Plan.md`](Active-Plan.md) | Open queue / gates |
| [`Wishlist.md`](Wishlist.md) | Staged S9–S21 / Backlog |
| [`EngineArchitecture.md`](EngineArchitecture.md) | Locked policies + diagrams |
| [`VulkanRhiGuide.md`](VulkanRhiGuide.md) | 面向 rendering 新手的 Vulkan/RHI 分层、帧流程、所有权和扩展指南 |
| [`VulkanRhiAudit-2026-09-19.md`](VulkanRhiAudit-2026-09-19.md) | Vulkan/RHI 代码审核、已处理问题和保留设计债 |
| [`ModernRenderingRoadmap.md`](ModernRenderingRoadmap.md) | 现代渲染底层按顺序落地的阶段、状态与完成门槛 |
| [`Archived-Plan.md`](Archived-Plan.md) | Closed stubs |
| [`Archived/plans/`](Archived/plans/) | Closed Plan + Progress |
| [`CLI.md`](CLI.md) | Engine CLI reference |
| [`RendererStatus.md`](RendererStatus.md) | Verified renderer capabilities, limitations and next priorities |
| [`BistroAudit-2026-09-16.md`](BistroAudit-2026-09-16.md) | Local Bistro assets, feature screenshots, defects and repeated Release performance results |
| [`BistroCompletion-2026-09-18.md`](BistroCompletion-2026-09-18.md) | Full material import, TAA/SSR fixes, draw/CSM measurements and failed DDGI radiance acceptance |
| [`DdgiRefactor-2026-09-19.md`](DdgiRefactor-2026-09-19.md) | World-space DDGI implementation, physical acceptance, synchronization and Bistro cost |
| [`SprintOutcomeValidation.md`](SprintOutcomeValidation.md) | Validation checklist |

**Open roadmap plans:** [`render-foundation-hardening_Plan.md`](render-foundation-hardening_Plan.md) · [`vulkan-rhi-hardening-epic_Plan.md`](vulkan-rhi-hardening-epic_Plan.md).
