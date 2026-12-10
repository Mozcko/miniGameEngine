#version 450

// Bloom downsample (#215): 13-tap filter (Jimenez 2014) from the level above; the first pass also applies the
// soft-knee brightness threshold.
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uSource;
layout(set = 3, binding = 0) uniform BloomDown {
    vec4 texel;  // xy: 1 / source size
    vec4 params; // x: threshold, y: knee, z: 1 = prefilter
} uBloom;

vec3 tap(vec2 offset) {
    return texture(uSource, inUv + offset * uBloom.texel.xy).rgb;
}

vec3 prefilter(vec3 c) {
    float brightness = max(c.r, max(c.g, c.b));
    float threshold = uBloom.params.x;
    float knee = max(uBloom.params.y, 1e-4);
    float soft = clamp(brightness - threshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    float contribution = max(soft, brightness - threshold) / max(brightness, 1e-4);
    return c * contribution;
}

void main() {
    vec3 a = tap(vec2(-2, -2)), b = tap(vec2(0, -2)), c = tap(vec2(2, -2));
    vec3 d = tap(vec2(-1, -1)), e = tap(vec2(1, -1));
    vec3 f = tap(vec2(-2, 0)), g = tap(vec2(0, 0)), h = tap(vec2(2, 0));
    vec3 i = tap(vec2(-1, 1)), j = tap(vec2(1, 1));
    vec3 k = tap(vec2(-2, 2)), l = tap(vec2(0, 2)), m = tap(vec2(2, 2));
    vec3 color = (d + e + i + j) * 0.125 + (a + c + k + m) * 0.03125 + (b + f + h + l) * 0.0625 + g * 0.125;
    if (uBloom.params.z > 0.5) color = prefilter(color);
    outColor = vec4(color, 1.0);
}
