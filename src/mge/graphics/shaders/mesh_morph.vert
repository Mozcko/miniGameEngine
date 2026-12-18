#version 450
#extension GL_GOOGLE_include_directive : require
// Mesh with morph targets (#368): mesh.vert plus the blended deltas of up to 8 targets (mge/morph.glsl)
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
    mat4 model;
    vec4 material; // x: procedural detail scale (per world unit), y: intensity (0 = no detail)
    vec4 flash;    // rgb: colour, a: amount (0 = off)
    uvec4 morph;
    uvec4 morphTargets[2];
    vec4 morphWeights[2];
};

#define MGE_MORPH_BINDING 0
#include "mge/morph.glsl"

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;
layout(location = 3) out vec3 outWorldNormal;
layout(location = 4) flat out vec2 outDetail;
layout(location = 5) flat out vec4 outFlash;

void main() {
    vec3 position = inPosition;
    vec3 normal = inNormal;
    applyMorph(position, normal);
    vec4 world = model * vec4(position, 1.0);
    gl_Position = viewProjection * world;
    outColor = inColor;
    outUv = inUv;
    outWorldPosition = world.xyz;
    outWorldNormal = mat3(model) * normal;
    outDetail = material.xy;
    outFlash = flash;
}
