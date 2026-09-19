// Derivative cotangent frame preserves the existing mesh format and mirrored UVs.
vec3 MaterialNormal(vec3 normal, vec3 worldPos, vec2 uv, vec3 encoded, vec4 surface, float twoChannel)
{
    vec3 n = normalize(normal);
    vec3 dpdx = dFdx(worldPos), dpdy = dFdy(worldPos);
    vec2 duvdx = dFdx(uv), duvdy = dFdy(uv);
    vec3 p1 = cross(dpdy, n), p2 = cross(n, dpdx);
    vec3 t = p1 * duvdx.x + p2 * duvdy.x;
    vec3 b = p1 * duvdx.y + p2 * duvdy.y;
    float denom = max(dot(t,t), dot(b,b));
    if (denom < 1e-12) return n;
    vec3 tangentNormal = encoded * 2.0 - 1.0;
    if (mod(twoChannel, 2.0) > 0.5) tangentNormal.z = sqrt(max(1.0 - dot(tangentNormal.xy, tangentNormal.xy), 0.0));
    tangentNormal.xy *= vec2(surface.y, surface.y * surface.z);
    return normalize(mat3(t * inversesqrt(denom), b * inversesqrt(denom), n) * tangentNormal);
}
