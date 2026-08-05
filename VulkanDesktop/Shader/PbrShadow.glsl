// PbrShadow.glsl — directional shadow compare (direct sun only). No #version.
// CONTRACT: shadowParams.x = SSR enabled; shadowParams.y = specular occlusion enabled;
// shadowParams.z = compare active (0/1); shadowParams.w = 1/shadowMapSize for PCF texel stride.
// IBL diffuse is not modulated by sun shadow; specular IBL uses sunShadow in deferred/forward.
// lightViewProj must be Vulkan ZO clip Z [0,1] (Gfx_MakeVulkanOrthoReverseZ). See ClipDepth.glsl.
#include "ClipDepth.glsl"

void Pbr_ShadowProject(mat4 lightViewProj, vec3 worldPos, out vec2 shadowUv, out float compareDepth)
{
    vec4 projectedCoord = lightViewProj * vec4(worldPos, 1.0);
    projectedCoord /= projectedCoord.w;
    shadowUv = Clip_NdcXYToUv(projectedCoord.xy);
    compareDepth = Clip_ZToFramebufferDepth(projectedCoord.z);
}

bool Pbr_ShadowCoordIsValid(vec2 shadowUv, float compareDepth)
{
    return shadowUv.x >= 0.0 && shadowUv.x <= 1.0 && shadowUv.y >= 0.0 && shadowUv.y <= 1.0 && compareDepth >= 0.0 && compareDepth <= 1.0;
}

float Pbr_ShadowCompareTap(sampler2DShadow shadowMap, vec2 shadowUv, float compareDepth)
{
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }

    // reverse-Z GREATER_OR_EQUAL. Out-of-frustum taps are explicitly lit above.
    return texture(shadowMap, vec3(shadowUv, compareDepth));
}

float Pbr_ShadowVisibility(sampler2DShadow shadowMap, mat4 lightViewProj, vec3 worldPos, vec4 shadowParams)
{
    if (shadowParams.z < 0.5) {
        return 1.0;
    }

    vec2 shadowUv;
    float compareDepth;
    Pbr_ShadowProject(lightViewProj, worldPos, shadowUv, compareDepth);
    if (!Pbr_ShadowCoordIsValid(shadowUv, compareDepth)) {
        return 1.0;
    }

    const float texel = shadowParams.w;
    if (texel <= 0.0) {
        return Pbr_ShadowCompareTap(shadowMap, shadowUv, compareDepth);
    }

    // 3x3 PCF — stable contact shadows without single-tap noise.
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 offset = vec2(float(x), float(y)) * texel;
            visibility += Pbr_ShadowCompareTap(shadowMap, shadowUv + offset, compareDepth);
        }
    }
    return visibility / 9.0;
}
