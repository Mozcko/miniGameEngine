#version 450
#extension GL_GOOGLE_include_directive : require

// Particles (#213): texture × colour, unlit. Additive pipelines add the result, alpha pipelines blend it.
layout(set = 2, binding = 0) uniform sampler2D particleTexture;
layout(set = 3, binding = 0) uniform Fog { // Volumetric (#527)
    mat4 fogVolumeClip;
    vec4 fogVolumeDepth;
    vec4 fogVolumeSlices;
    vec4 particleOptions; // x: 0 = additive, which only gets darker: the light of the fog is already there
};
#define MGE_FOG_VOLUME_BINDING 1
#include "mge/fog.glsl"

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec3 inWorldPosition;
layout(location = 0) out vec4 outColor;

void main() {
    outColor = texture(particleTexture, inUv) * inColor;
    vec4 fog = volumetricFog(inWorldPosition);
    outColor.rgb = outColor.rgb * fog.a + fog.rgb * particleOptions.x;
}
