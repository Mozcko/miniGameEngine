#version 450
// Motion blur (#523): the longest motion in each tile of 16 × 16 pixels, as half of the way it blurs, in pixels
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec2 outMotion;

layout(set = 2, binding = 0) uniform sampler2D uMotion;

layout(set = 3, binding = 0) uniform Tiles {
    vec4 size;   // xy: of the scene
    vec4 params; // x: share of the frame that the shutter is open, y: longest blur in pixels
};

void main() {
    const ivec2 first = ivec2(gl_FragCoord.xy) * 16;
    vec2 longest = vec2(0.0);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const vec2 m = texelFetch(uMotion, min(first + ivec2(x, y), ivec2(size.xy) - 1), 0).rg;
            if (dot(m * size.xy, m * size.xy) > dot(longest, longest)) longest = m * size.xy;
        }
    longest *= 0.5 * params.x;
    outMotion = longest * min(1.0, 0.5 * params.y / max(length(longest), 1e-6));
}
