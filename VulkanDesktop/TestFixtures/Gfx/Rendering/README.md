# Rendering regression fixture

Two XY planes: a neutral floor and an elevated 4×4 alpha checker. Textures are procedural
64×64 RGBA TGA assets (white RGB, alternating alpha 0/255); no external downloads or licenses.
The sun points toward (0.5, 0.5, 1), separating the cast shadow from the visible card.

Run `powershell -File Scripts/Verify-RendererQuality.ps1` from the repository root after building.
The script writes profiles and captures into `Logs/RendererQuality`, compares MASK/opaque
shadow coverage, checks material-path and GPU-cull image parity, CSM counts, and verifies that
zero exposure suppresses Bloom too. Each run must exit normally without validation errors.

The checks compare variants of the same scene, rather than hardcoding a GPU-specific golden
image. They do not cover moving-camera TAA ghosting, all shadow angles, or general art quality.
