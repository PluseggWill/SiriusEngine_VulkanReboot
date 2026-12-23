#version 450
#extension GL_EXT_nonuniform_qualifier : enable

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

#define VK_MAX_BINDLESS_TEXTURES 1024
layout(set = 1, binding = 0) uniform sampler2D u_Textures[VK_MAX_BINDLESS_TEXTURES];

struct GpuMaterialEntry {
    uint textureIndex;
    float roughness;
    float metallic;
    float alpha;
    uint alphaMode;
    vec4 baseColorFactor;
    vec4 emissiveFactor;
    uvec4 channelTextures;
    vec4 surface; // cutoff, normal scale, normal Y sign, occlusion strength
};

layout(set = 1, binding = 1) readonly buffer MaterialTable {
    GpuMaterialEntry entries[];
} materials;

layout(location = 0) in vec3 inColor;
layout(location = 1) in vec2 inTexCoord;
layout(location = 2) in vec3 inWorldNormal;
layout(location = 3) in vec3 inWorldPos;
layout(location = 4) flat in uint inMaterialIndex;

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
    const GpuMaterialEntry mat = materials.entries[inMaterialIndex];

    const vec3 geometricNormal = cross(dFdx(inWorldPos), dFdy(inWorldPos));
    if (!gl_FrontFacing && mat.emissiveFactor.w < 2.0) discard;
    const vec4 texSample = texture(nonuniformEXT(u_Textures[mat.textureIndex]), inTexCoord);
    const vec3 albedo = mix(inColor, texSample.rgb, textureBlend) * mat.baseColorFactor.rgb;
    const float opacity = texSample.a * mat.alpha * mat.baseColorFactor.a;
    if (mat.alphaMode == kAlphaModeMask && opacity < mat.surface.x) {
        discard;
    }

    vec3 N = normalize(inWorldNormal) * (gl_FrontFacing ? 1.0 : -1.0);
    if (mat.channelTextures.x != 0xffffffffu) N = MaterialNormal(N, inWorldPos, inTexCoord, texture(nonuniformEXT(u_Textures[mat.channelTextures[0]]), inTexCoord).xyz, mat.surface, mat.emissiveFactor.w);
    vec3 orm = vec3(1.0);
    if (mat.channelTextures.y != 0xffffffffu) orm = texture(nonuniformEXT(u_Textures[mat.channelTextures[1]]), inTexCoord).rgb;
    float occlusion = orm.r;
    if (mat.channelTextures.w != 0xffffffffu) occlusion = texture(nonuniformEXT(u_Textures[mat.channelTextures[3]]), inTexCoord).r;
    occlusion = mix(1.0, occlusion, mat.surface.w);
    vec3 emission = mat.emissiveFactor.rgb;
    if (mat.channelTextures.z != 0xffffffffu) emission *= texture(nonuniformEXT(u_Textures[mat.channelTextures[2]]), inTexCoord).rgb;
    const vec3 V = normalize(envData.viewWorldPos.xyz - inWorldPos);
    const vec2 mr = Pbr_ClampMetallicRoughness(mat.metallic * orm.b, mat.roughness * orm.g);

    vec3 specularIbl;
    const float viewDepth = -(cameraData.view * vec4(inWorldPos, 1.0)).z;
    const float sunShadow = Pbr_ShadowVisibilityArray(inWorldPos, geometricNormal, viewDepth);
    vec3 color = Pbr_EvalSceneAmbient(N, V, albedo, mr.x, mr.y, envData.ambientColor.rgb, sunShadow, specularIbl);
    color *= occlusion;
    color += emission;
    color += specularIbl;

    const vec3 sunRadiance = envData.sunlightColor.rgb * envData.sunlightColor.a * sunShadow;
    color += Pbr_EvalDirect(N, V, normalize(envData.sunlightDirection.xyz), albedo, mr.x, mr.y, sunRadiance);

    outColor = vec4(color, clamp(opacity, 0.0, 1.0));
    outColor = applyDebugView(outColor, N, sunShadow, viewDepth);
}
