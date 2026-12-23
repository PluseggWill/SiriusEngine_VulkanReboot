# Bistro material, temporal and submission completion

Status: Closed (2026-09-18). The first five implementation items passed the tested acceptance
scope. DDGI acceptance completed with a failed radiance/visibility verdict; genuine GI and
analytic-light import remain in the [quality epic](../../bistro-quality-dogfood_Plan.md).

1. Preserve source PBR channels, alpha/cutoff, normal convention, emissive and material factors through import, scene parsing, descriptors and both shading paths.
2. Correct TAA coordinate/history handling; verify deterministic static frames and camera motion.
3. Correct SSR geometry intersection/history handling against properly imported materials.
4. Reduce CSM submission overhead with a measured implementation; retain dynamic-scene and fallback correctness.
5. Batch compatible static geometry without merging transparent sorting units; compare draws, CPU frame time and images.
6. Validate DDGI initialization, light response, visibility and temporal behavior; fix failures and describe remaining algorithm limits.

Preserve the 2026-09-16 audit artifacts as the before baseline. Use new output directories.
Each stage requires builds and focused regressions; final checks include Debug/Release CI,
shader regeneration, validation-enabled Bistro captures, reference/batch comparisons and
repeated Release profiling without capture or validation. No commits are requested.
