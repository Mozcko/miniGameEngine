#version 450
#extension GL_GOOGLE_include_directive : require

// Procedural sky (mge/sky.glsl): vertical gradient from ray.y, sun disc + glow, and
// hash-based stars above the horizon (no textures).
// Note: Procedural clouds omitted in this version, planned for future work.

#include "mge/sky.glsl"

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

layout(set = 3, binding = 0) uniform SkyUniforms {
    mat4 inverseViewProjection;
    vec4 cameraPosition;
    vec4 zenithColor;
    vec4 horizonColor;
    vec4 groundColor;
    vec4 sunDirection; // Direction the light travels toward
    vec4 sunColor;
    vec4 sunParams;    // x: sunSize (cos radius), y: sunGlow, z: starsIntensity, w: starsSeed
    mat4 fogVolumeClip; // Volumetric fog (#527)
    vec4 fogVolumeDepth;
    vec4 fogVolumeSlices;
};
#define MGE_FOG_VOLUME_BINDING 0
#include "mge/fog.glsl"

void main() {
    // Reconstruct world-space view ray (SDL GPU NDC: Y up, Z in [0, 1])
    vec4 target = inverseViewProjection * vec4(inNdc, 1.0, 1.0);
    vec3 worldPos = target.xyz / target.w;
    vec3 ray = normalize(worldPos - cameraPosition.xyz);

    vec3 sky = proceduralSky(ray, zenithColor.rgb, horizonColor.rgb, groundColor.rgb, sunDirection.xyz,
                             sunColor.rgb, sunParams, 1.0, 1.0);
    vec4 fog = volumetricFogAt(inNdc, 1e30); // Behind all of it
    outColor = vec4(sky * fog.a + fog.rgb, 1.0);
}
