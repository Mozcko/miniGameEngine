#version 450
#extension GL_GOOGLE_include_directive : require

// Water (#526): the mesh, moved up and down by the waves at each place (WaterWaves). It needs vertices for
// that: with few of them it stays flat, and only the light shows the waves.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;

#define MGE_WATER_SET 1
#define MGE_WATER_BINDING 0
#include "mge/water.glsl"

layout(location = 0) out vec3 outWorldPosition;

void main() {
    vec4 world = waterModel * vec4(inPosition, 1.0);
    float height = 0.0;
    for (int i = 0; i < MGE_WATER_WAVES; ++i)
        height += waves[i].w * sin(dot(waves[i].xy, world.xz) + waves[i].z);
    world.y += height;
    outWorldPosition = world.xyz;
    gl_Position = waterViewProjection * world;
}
