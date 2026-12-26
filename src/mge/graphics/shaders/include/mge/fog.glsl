// What the volumetric fog of a view (#527, VolumetricFog) does to what is behind it. After a uniform block with
// fogVolumeClip, fogVolumeDepth and fogVolumeSlices (VolumetricFog::Uniform) and with MGE_FOG_VOLUME_BINDING.
#ifndef MGE_FOG_GLSL
#define MGE_FOG_GLSL

// Cells along x, y (up) and into the picture: rgb = the light that the fog adds between the camera and the far
// side of the cell, a = how much of what is behind is left
layout(set = 2, binding = MGE_FOG_VOLUME_BINDING) uniform sampler3D fogVolume;

vec4 volumetricFogAt(vec2 ndc, float depth) {
    if (fogVolumeSlices.x < 0.5) return vec4(0.0, 0.0, 0.0, 1.0);
    float slice = sqrt(clamp(depth * fogVolumeSlices.y, 0.0, 1.0)) * fogVolumeSlices.x;
    vec4 fog = textureLod(fogVolume, vec3(ndc * 0.5 + 0.5, (slice - 0.5) / fogVolumeSlices.x), 0.0);
    return slice < 1.0 ? mix(vec4(0.0, 0.0, 0.0, 1.0), fog, slice) : fog;
}

// Between the camera and a point that it sees
vec4 volumetricFog(vec3 worldPosition) {
    vec4 clip = fogVolumeClip * vec4(worldPosition, 1.0);
    return volumetricFogAt(clip.xy / clip.w, dot(fogVolumeDepth, vec4(worldPosition, 1.0)));
}

#endif // MGE_FOG_GLSL
