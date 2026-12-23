# Renderer quality and verification

Status: Closed (2026-09-13).

The checked-in renderer has extensive features, but its current CSM/RHI merge does not build,
and prior smoke runs did not establish visual correctness. Restore a trustworthy baseline
before expanding the rendering roadmap.

1. Repair stale pass-state access, missing array-layer views, and shadow synchronization.
2. Fix CSM camera/projection math and match MASK shadow opacity to camera passes.
3. Harden GPU culling and Bloom; add a tunable soft knee and use resolved TAA color.
4. Add PNG GPU readback and isolated tuning profiles, then exercise image-based regressions.
5. Restore a runnable Sponza default and publish verified status and remaining work.

Validation: Debug x64 build, clang-format, GfxTests, repeatable shader generation,
Sponza CPU/GPU smoke, and validation-enabled GPU image regressions covering both material paths.
Capture is an opt-in debugging operation that stalls the GPU; normal rendering remains asynchronous.
Full Bistro acceptance requires the locally imported ORCA assets, which are absent on this machine.

Touch points: Gfx shadow math/pass, RenderCore RHI/culling/post/swapchain, GLSL and generated
SPIR-V, CLI/tuning, test fixtures, verification scripts and project documentation.

This iteration does not establish production readiness. Advanced materials, normal maps,
content import correctness, temporal motion/disocclusion, large-scene performance, device-loss
recovery, and broader hardware coverage still need their own acceptance work.
