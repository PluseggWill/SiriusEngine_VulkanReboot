// Set 0 lighting resources. Keep the std140 layout in sync with Gpu_LightingGlobals.
layout(set = 0, binding = 2) uniform LightingGlobals {
    mat4 lightViewProj[4];
    vec4 shadowParams;    // x = SSR enabled, y = specular occlusion enabled, z = compare active (0/1), w = 1/shadowMapSize
    vec4 iblParams;       // x = intensity, y = enabled, z = prefilter max mip, w = cascade debug tint
    vec4 cascadeSplits;   // xyz = view-space far splits; w = cascade count
    vec4 cascadeTexelSize;
    vec4 shadowExtra;     // x = far, y = normal bias texels, z = fade fraction, w = near
    vec4 shadowViewDepth;
} lightingGlobals;

layout(set = 0, binding = 3) uniform sampler2DArrayShadow shadowMap;
layout(set = 0, binding = 4) uniform samplerCube irradianceMap;
layout(set = 0, binding = 5) uniform samplerCube prefilterMap;
layout(set = 0, binding = 6) uniform sampler2D brdfLut;
layout(set = 0, binding = 7) uniform samplerCube skyMap;
layout(set = 0, binding = 8) uniform sampler2D aoMap;  // reserved; forward path does not sample yet (1x1 white fallback)

#include "PbrShadow.glsl"

// Returns (diffuseIbl, specularIbl) — AO applies to diffuse only (mirrors DeferredLighting split).
vec3 Pbr_EvalSceneAmbient(vec3 N, vec3 V, vec3 albedo, float metallic, float roughness, vec3 fallbackAmbient, float sunShadow, out vec3 outSpecularIbl)
{
    outSpecularIbl = vec3(0.0);
    const uint iblEnabled = uint(lightingGlobals.iblParams.y + 0.5);
    if (iblEnabled != 0u) {
        const float clampedRoughness = clamp(max(roughness, PBR_MIN_ROUGHNESS), 0.0, 1.0);
        const vec3  F0               = mix(vec3(PBR_DIELECTRIC_F0), albedo, metallic);
        const vec3  R                = reflect(-V, N);
        const float NdotV            = max(dot(N, V), 0.0);
        const vec3  F                = Pbr_FresnelSchlick(NdotV, F0);
        const vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
        vec3 diffuseIbl = Pbr_SampleIrradiance(irradianceMap, N) * kD * albedo * lightingGlobals.iblParams.x;
        const vec3  prefilteredColor = Pbr_SamplePrefilter(prefilterMap, R, clampedRoughness, lightingGlobals.iblParams.z);
        const vec2  brdf             = Pbr_BrdfLut(NdotV, clampedRoughness, brdfLut);
        outSpecularIbl = prefilteredColor * (F * brdf.x + brdf.y) * sunShadow * lightingGlobals.iblParams.x;
        return diffuseIbl;
    }
    return fallbackAmbient * albedo;
}
