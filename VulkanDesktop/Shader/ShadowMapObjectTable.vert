#version 450

layout(push_constant) uniform ShadowPush {
    mat4 lightViewProj;
    uint materialIndex;
} pc;

layout(set = 0, binding = 0) readonly buffer ShadowObjects {
    mat4 model[];
} shadowObjects;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inTexCoord;
layout(location = 3) in vec3 inNormal;
layout(location = 0) out vec2 texCoord;
layout(location = 1) flat out uint materialIndex;

void main()
{
    const uint objectIndex = gl_InstanceIndex;
    const vec4 worldPosition = shadowObjects.model[objectIndex] * vec4(inPosition, 1.0);
    gl_Position = pc.lightViewProj * worldPosition;
    texCoord = inTexCoord;
    materialIndex = pc.materialIndex;
}
