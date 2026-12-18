#version 450

// SSAO blur (#366): depth-aware 4×4 box over the half-resolution AO (weights fall off with the view-depth
// difference, so occlusion doesn't bleed across silhouettes).
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uAo;
layout(set = 2, binding = 1) uniform sampler2D uDepth;

layout(set = 3, binding = 0) uniform Blur {
    mat4 inverseProjection;
    vec4 texel; // xy: 1 / AO size, z: depth sharpness (relative depth difference)
} uBlur;

float viewZ(vec2 uv) {
    float depth = textureLod(uDepth, uv, 0.0).r;
    vec4 p = uBlur.inverseProjection * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    return p.z / p.w;
}

void main() {
    float centre = viewZ(inUv);
    float sum = 0.0;
    float weight = 0.0;
    for (int y = -2; y < 2; ++y)
        for (int x = -2; x < 2; ++x) {
            vec2 uv = inUv + (vec2(x, y) + 0.5) * uBlur.texel.xy;
            float w = exp(-abs(viewZ(uv) - centre) / max(abs(centre), 1e-3) * uBlur.texel.z);
            sum += textureLod(uAo, uv, 0.0).r * w;
            weight += w;
        }
    float ao = sum / max(weight, 1e-5);
    outColor = vec4(ao, ao, ao, 1.0);
}
