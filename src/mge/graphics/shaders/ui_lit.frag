#version 450
#extension GL_GOOGLE_include_directive : require
// 2D in the light of Lighting2D (#529): ui.frag times the light
#define MGE_LIGHTING_2D_BINDING 2
#include "mge/lighting2d.glsl"
#define MGE_TEXT_BINDING 1
#include "mge/text.glsl"

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec2 inWorld;
layout(location = 3) flat in vec3 inFrame; // Which way u goes; z: 0 not lit, ±1 lit, ±2 with a normal map

layout(set = 2, binding = 0) uniform sampler2D image;
layout(set = 2, binding = 1) uniform sampler2D normals;

layout(location = 0) out vec4 outColor;

void main() {
    outColor = texel2D(image, inUv) * inColor;
    vec3 bump = texture(normals, inUv).xyz * 2.0 - 1.0;
    if (inFrame.z == 0.0) return;
    vec3 normal = vec3(0.0, 0.0, 1.0);
    if (abs(inFrame.z) > 1.5) {
        // y goes down in the world, and up in the texture unless it is mirrored
        vec2 up = vec2(inFrame.y, -inFrame.x) * sign(inFrame.z);
        normal = normalize(vec3(inFrame.xy * bump.x + up * bump.y, max(bump.z, 1e-3)));
    }
    outColor.rgb *= light2D(inWorld, normal);
}
