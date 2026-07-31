#version 450

#include "PbrDirect.glsl"
#include "PbrIbl.glsl"

layout(set = 0, binding = 0) uniform CameraData {
    mat4 view;
    mat4 proj;
    mat4 currViewProj;
    mat4 prevViewProj;
    vec4 temporalJitterAndFlags;
} cameraData;

#include "LightingBindings.glsl"

layout(set = 0, binding = 1) uniform EnvironmentData {
    vec4 fogColor;
    vec4 fogDistances;  // z = texture blend; w = Gfx_DebugViewMode
    vec4 ambientColor;
    vec4 sunlightDirection;
    vec4 sunlightColor;
    vec4 viewWorldPos;
} envData;

layout(set = 1, binding = 0) uniform sampler2D texSampler;
layout(set = 1, binding = 1) uniform MaterialData {
    vec4 baseColorFactor;
    float roughness;
    float metallic;
    float alpha;
    uint alphaMode;  // 0=opaque, 1=mask, 2=blend
} material;

layout(location = 0) in vec3 inColor;
layout(location = 1) in vec2 inTexCoord;
layout(location = 2) in vec3 inWorldNormal;
layout(location = 3) in vec3 inWorldPos;
layout(location = 4) flat in uint inMaterialIndex;  // unused on batch material path

layout(location = 0) out vec4 outColor;

const uint kAlphaModeMask = 1u;
const uint kDebugViewDepth = 1u;
const uint kDebugViewWorldNormal = 2u;
const uint kDebugViewShadowMap = 3u;

vec3 cameraForwardWorld()
{
    return normalize((inverse(cameraData.view) * vec4(0.0, 0.0, -1.0, 0.0)).xyz);
}

vec4 applyDebugView(vec4 aLitColor, vec3 aWorldNormal, vec3 aWorldPos)
{
    const uint viewMode = uint(envData.fogDistances.w + 0.5);
    if (viewMode == kDebugViewDepth) {
        return vec4(vec3(gl_FragCoord.z), 1.0);
    }
    if (viewMode == kDebugViewWorldNormal) {
        return vec4(normalize(aWorldNormal) * 0.5 + 0.5, 1.0);
    }
    if (viewMode == kDebugViewShadowMap) {
        const float visibility = Pbr_SceneSunShadow(aWorldPos, envData.viewWorldPos.xyz, cameraForwardWorld());
        return vec4(vec3(visibility), 1.0);
    }
    return aLitColor;
}

void main()
{
    const float textureBlend = clamp(envData.fogDistances.z, 0.0, 1.0);
    const vec4 texSample = texture(texSampler, inTexCoord);
    const vec3 albedo = mix(inColor, texSample.rgb, textureBlend) * material.baseColorFactor.rgb;
    const float opacity = texSample.a * material.alpha * material.baseColorFactor.a;
    if (material.alphaMode == kAlphaModeMask && opacity < 0.5) {
        discard;
    }
#ifdef ALPHA_CLIP
    if (opacity < 0.5) {
        discard;
    }
#endif

    const vec3 N = normalize(inWorldNormal);
    const vec3 V = normalize(envData.viewWorldPos.xyz - inWorldPos);
    const vec2 mr = Pbr_ClampMetallicRoughness(material.metallic, material.roughness);

    vec3 specularIbl;
    const vec3 camForward = cameraForwardWorld();
    vec3 color = Pbr_EvalSceneAmbient(N, V, albedo, mr.x, mr.y, envData.ambientColor.rgb, inWorldPos, envData.viewWorldPos.xyz, camForward, specularIbl);
    color += specularIbl;  // specular IBL not AO-attenuated (environment-wide reflections)

    const vec3 sunRadiance = Pbr_EvalSceneSunRadiance(inWorldPos, envData.sunlightColor.rgb * envData.sunlightColor.a, envData.viewWorldPos.xyz, camForward);
    color += Pbr_EvalDirect(N, V, normalize(envData.sunlightDirection.xyz), albedo, mr.x, mr.y, sunRadiance);

    outColor = vec4(color, clamp(opacity, 0.0, 1.0));
    outColor = applyDebugView(outColor, N, inWorldPos);
}
