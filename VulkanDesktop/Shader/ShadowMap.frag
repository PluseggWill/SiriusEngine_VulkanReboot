#version 450

// Depth-only directional shadow. Empty FS is intentional (depth from VS).
// TODO(shadow-alpha): sample baseColor alpha + MASK discard so foliage cards cast cutout shadows
// (GBuffer/forward already discard; casters still write solid quads).
void main()
{
}
