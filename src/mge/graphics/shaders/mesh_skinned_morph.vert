#version 450
#extension GL_GOOGLE_include_directive : require
// Skinned mesh with morph targets (#368): the deltas are applied in bind space, then skinned (as glTF does)
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

layout(std430, set = 0, binding = 0) readonly buffer Joints {
    mat4 joints[];
};

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
    mat4 model;
    vec4 material; // x: procedural detail scale (per world unit), y: intensity (0 = no detail)
    uvec4 skin;    // x: first joint in the palette, y: joint count
    vec4 flash;    // rgb: colour, a: amount (0 = off)
    uvec4 morph;
    uvec4 morphTargets[2];
    vec4 morphWeights[2];
};

#define MGE_MORPH_BINDING 1
#include "mge/morph.glsl"

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;
layout(location = 3) out vec3 outWorldNormal;
layout(location = 4) flat out vec2 outDetail;
layout(location = 5) flat out vec4 outFlash;

mat4 jointMatrix(uint index) {
    return joints[skin.x + min(index, skin.y - 1u)];
}

void main() {
    vec3 position = inPosition;
    vec3 normal = inNormal;
    applyMorph(position, normal);
    const mat4 skinMatrix = inWeights.x * jointMatrix(inJoints.x) + inWeights.y * jointMatrix(inJoints.y) +
                            inWeights.z * jointMatrix(inJoints.z) + inWeights.w * jointMatrix(inJoints.w);
    vec4 world = model * (skinMatrix * vec4(position, 1.0));
    gl_Position = viewProjection * world;
    outColor = inColor;
    outUv = inUv;
    outWorldPosition = world.xyz;
    outWorldNormal = mat3(model) * (mat3(skinMatrix) * normal);
    outDetail = material.xy;
    outFlash = flash;
}
