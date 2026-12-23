#version 450

#include "PbrDirect.glsl"
#include "MaterialNormal.glsl"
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
    vec4 emissiveFactor;
    uvec4 channelTextures;
    vec4 surface; // cutoff, normal scale, normal Y sign, occlusion strength
} material;
layout(set = 1, binding = 2) uniform sampler2D normalTexture;
layout(set = 1, binding = 3) uniform sampler2D ormTexture;
layout(set = 1, binding = 4) uniform sampler2D emissiveTexture;
layout(set = 1, binding = 5) uniform sampler2D occlusionTexture;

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
const uint kDebugViewCascade = 8u;

vec4 applyDebugView(vec4 aLitColor, vec3 aWorldNormal, float sunShadow, float viewDepth)
{
    const uint viewMode = uint(envData.fogDistances.w + 0.5);
    if (viewMode == kDebugViewDepth) {
        return vec4(vec3(gl_FragCoord.z), 1.0);
    }
    if (viewMode == kDebugViewWorldNormal) {
        return vec4(normalize(aWorldNormal) * 0.5 + 0.5, 1.0);
    }
    if (viewMode == kDebugViewShadowMap || viewMode == kDebugViewCascade) {
        return vec4(Pbr_ShadowDebugColor(sunShadow, viewDepth, viewMode == kDebugViewCascade), 1.0);
    }
    return aLitColor;
}

void main()
{
    const float textureBlend = clamp(envData.fogDistances.z, 0.0, 1.0);
    const vec3 geometricNormal = cross(dFdx(inWorldPos), dFdy(inWorldPos));
    if (!gl_FrontFacing && material.emissiveFactor.w < 2.0) discard;
    const vec4 texSample = texture(texSampler, inTexCoord);
    const vec3 albedo = mix(inColor, texSample.rgb, textureBlend) * material.baseColorFactor.rgb;
    const float opacity = texSample.a * material.alpha * material.baseColorFactor.a;
    if (material.alphaMode == kAlphaModeMask && opacity < material.surface.x) {
        discard;
    }
#ifdef ALPHA_CLIP
    if (opacity < material.surface.x) {
        discard;
    }
#endif

    vec3 N = normalize(inWorldNormal) * (gl_FrontFacing ? 1.0 : -1.0);
    if (material.channelTextures.x != 0xffffffffu) N = MaterialNormal(N, inWorldPos, inTexCoord, texture(normalTexture, inTexCoord).xyz, material.surface, material.emissiveFactor.w);
    vec3 orm = vec3(1.0);
    if (material.channelTextures.y != 0xffffffffu) orm = texture(ormTexture, inTexCoord).rgb;
    float occlusion = orm.r;
    if (material.channelTextures.w != 0xffffffffu) occlusion = texture(occlusionTexture, inTexCoord).r;
    occlusion = mix(1.0, occlusion, material.surface.w);
    vec3 emission = material.emissiveFactor.rgb;
    if (material.channelTextures.z != 0xffffffffu) emission *= texture(emissiveTexture, inTexCoord).rgb;
    const vec3 V = normalize(envData.viewWorldPos.xyz - inWorldPos);
    const vec2 mr = Pbr_ClampMetallicRoughness(material.metallic * orm.b, material.roughness * orm.g);

    vec3 specularIbl;
    const float viewDepth = -(cameraData.view * vec4(inWorldPos, 1.0)).z;
    const float sunShadow = Pbr_ShadowVisibilityArray(inWorldPos, geometricNormal, viewDepth);
    vec3 color = Pbr_EvalSceneAmbient(N, V, albedo, mr.x, mr.y, envData.ambientColor.rgb, sunShadow, specularIbl);
    color *= occlusion;
    color += emission;
    color += specularIbl;  // specular IBL not AO-attenuated (environment-wide reflections)

    const vec3 sunRadiance = envData.sunlightColor.rgb * envData.sunlightColor.a * sunShadow;
    color += Pbr_EvalDirect(N, V, normalize(envData.sunlightDirection.xyz), albedo, mr.x, mr.y, sunRadiance);

    outColor = vec4(color, clamp(opacity, 0.0, 1.0));
    outColor = applyDebugView(outColor, N, sunShadow, viewDepth);
}
