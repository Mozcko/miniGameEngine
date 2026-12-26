#version 450
// Motion blur (#523), after McGuire et al. 2012, "A Reconstruction Filter for Plausible Motion Blur": samples along
// the longest motion around; each counts if it moves over this pixel, or if this pixel moves over it
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uScene;
layout(set = 2, binding = 1) uniform sampler2D uMotion;
layout(set = 2, binding = 2) uniform sampler2D uSpread;
layout(set = 2, binding = 3) uniform sampler2D uDepth;

layout(set = 3, binding = 0) uniform Blur {
    mat4 inverseProjection;
    vec4 size;   // xy: of the scene, zw: 1 / size
    vec4 params; // x: share of the frame that the shutter is open, y: longest blur in pixels, z: samples
};

float viewDistance(ivec2 p) {
    const vec2 uv = (vec2(p) + 0.5) * size.zw;
    const vec4 v = inverseProjection * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, texelFetch(uDepth, p, 0).r, 1.0);
    return abs(v.z / v.w);
}
// Half of the way that the pixel blurs
float reach(ivec2 p) {
    return clamp(length(texelFetch(uMotion, p, 0).rg * size.xy) * 0.5 * params.x, 0.0, 0.5 * params.y);
}
float cone(float d, float r) {
    return clamp(1.0 - d / max(r, 1e-3), 0.0, 1.0);
}
float cylinder(float d, float r) {
    return 1.0 - smoothstep(0.95 * r, 1.05 * r + 1e-3, d);
}

void main() {
    const ivec2 pixel = ivec2(inUv * size.xy);
    const vec3 here = texelFetch(uScene, pixel, 0).rgb;
    const vec2 way = texelFetch(uSpread, pixel / 16, 0).rg;
    if (length(way) < 0.5) {
        outColor = vec4(here, 1.0);
        return;
    }
    const float z = viewDistance(pixel);
    const float r = reach(pixel);
    // Another start for each pixel hides the steps (interleaved gradient noise)
    const float noise = fract(52.9829189 * fract(dot(vec2(pixel) + 0.5, vec2(0.06711056, 0.00583715)))) - 0.5;
    const int count = int(params.z);
    float weight = 1.0 / max(r, 0.5);
    vec3 sum = here * weight;
    for (int i = 0; i < count; ++i) {
        const float t = (float(i) + 0.5 + noise) / float(count) * 2.0 - 1.0;
        const ivec2 p = ivec2(floor(vec2(pixel) + 0.5 + way * t));
        if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, ivec2(size.xy)))) continue;
        const float d = length(way * t);
        const float zp = viewDistance(p);
        const float rp = reach(p);
        const float soft = 0.05 * min(z, zp) + 1e-5;
        const float front = clamp(1.0 + (z - zp) / soft, 0.0, 1.0);
        const float behind = clamp(1.0 + (zp - z) / soft, 0.0, 1.0);
        const float w = front * cone(d, rp) + behind * cone(d, r) + 2.0 * cylinder(d, rp) * cylinder(d, r);
        weight += w;
        sum += w * texelFetch(uScene, p, 0).rgb;
    }
    outColor = vec4(sum / weight, 1.0);
}
