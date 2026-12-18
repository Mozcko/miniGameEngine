#version 450

// Post-processing composite (#215): scene × SSAO (#366) + bloom → exposure → tonemap → colour grading LUT → vignette →
// palette quantization with ordered dithering. The scene holds display-encoded colours (the renderer writes
// gamma-space values to an SDR swapchain), so tonemapping works in linear space (gamma 2.2) and converts back.
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uScene;
layout(set = 2, binding = 1) uniform sampler2D uBloom;
layout(set = 2, binding = 2) uniform sampler2D uLut; // size² × size strip: x = r + b * size, y = g
layout(set = 2, binding = 3) uniform sampler2D uAo;  // Ambient visibility (R), half resolution

layout(set = 3, binding = 0) uniform Composite {
    vec4 tone;     // x: exposure, y: tonemap (0 none, 1 ACES, 2 AgX), z: bloom intensity (0 = off), w: LUT size (0 = off)
    vec4 vignette; // x: strength, y: radius, z: softness
    vec4 quantize; // x: levels per channel (0 = off), y: dither (0/1)
    vec4 scene;    // xy: scene size in pixels (dithering is in scene pixels)
    vec4 ao;       // x: 1 = apply uAo
} uPost;

vec3 toLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
vec3 toDisplay(vec3 c) { return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2)); }

// ACES filmic fit (Narkowicz 2015)
vec3 aces(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

// AgX (minimal fit, Wrensch 2023): inset matrix, log2 encoding, sigmoid polynomial, outset matrix
vec3 agx(vec3 color) {
    const mat3 inset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051, 0.0784335999999992,
                            0.878468636469772, 0.0784336, 0.0792237451477643, 0.0791661274605434,
                            0.879142973793104);
    const mat3 outset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438, -0.0980208811401368,
                             1.15190312990417, -0.0980434501171241, -0.0990297440797205, -0.0989611768448433,
                             1.15107367264116);
    const float minEv = -12.47393;
    const float maxEv = 4.026069;
    color = inset * max(color, vec3(1e-10));
    color = clamp((log2(color) - minEv) / (maxEv - minEv), 0.0, 1.0);
    vec3 x2 = color * color;
    vec3 x4 = x2 * x2;
    color = 15.5 * x4 * x2 - 40.14 * x4 * color + 31.96 * x4 - 6.868 * x2 * color + 0.4298 * x2 +
            0.1191 * color - 0.00232;
    color = outset * color;
    return pow(max(color, vec3(0.0)), vec3(2.2)); // AgX output is display-encoded: back to linear
}

vec3 sampleLut(vec3 c, float size) {
    c = clamp(c, 0.0, 1.0) * (size - 1.0);
    float b0 = floor(c.b);
    float b1 = min(b0 + 1.0, size - 1.0);
    vec2 texel = 1.0 / vec2(size * size, size);
    vec2 uv0 = (vec2(c.r + b0 * size, c.g) + 0.5) * texel;
    vec2 uv1 = (vec2(c.r + b1 * size, c.g) + 0.5) * texel;
    return mix(texture(uLut, uv0).rgb, texture(uLut, uv1).rgb, c.b - b0);
}

float bayer4(ivec2 p) {
    const float m[16] = float[](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0,
                                13.0, 5.0);
    return (m[(p.y & 3) * 4 + (p.x & 3)] + 0.5) / 16.0;
}

void main() {
    vec3 color = texture(uScene, inUv).rgb;
    // SSAO darkens in linear light: (c^2.2 · ao)^(1/2.2) = c · ao^(1/2.2), without clamping HDR values
    if (uPost.ao.x > 0.0) color *= pow(texture(uAo, inUv).r, 1.0 / 2.2);
    if (uPost.tone.z > 0.0) color += texture(uBloom, inUv).rgb * uPost.tone.z;

    int tonemap = int(uPost.tone.y + 0.5);
    if (uPost.tone.x != 1.0 || tonemap != 0) {
        vec3 linearColor = toLinear(color) * uPost.tone.x;
        if (tonemap == 1) linearColor = aces(linearColor);
        else if (tonemap == 2) linearColor = agx(linearColor);
        color = toDisplay(linearColor);
    }
    color = clamp(color, 0.0, 1.0);

    if (uPost.tone.w > 0.0) color = sampleLut(color, uPost.tone.w);

    if (uPost.vignette.x > 0.0) {
        vec2 d = inUv - 0.5;
        float dist = length(d * vec2(uPost.scene.x / uPost.scene.y, 1.0)) /
                     length(vec2(0.5 * uPost.scene.x / uPost.scene.y, 0.5));
        float v = smoothstep(uPost.vignette.y, uPost.vignette.y - max(uPost.vignette.z, 1e-3), dist);
        color *= mix(1.0, v, uPost.vignette.x);
    }

    if (uPost.quantize.x >= 2.0) {
        float steps = uPost.quantize.x - 1.0;
        float threshold = 0.5;
        if (uPost.quantize.y > 0.5) threshold = bayer4(ivec2(floor(inUv * uPost.scene.xy)));
        color = floor(color * steps + threshold) / steps;
    }
    outColor = vec4(color, 1.0);
}
