#version 450
// Motion blur (#523): the longest motion of a tile and its neighbours, which can blur into it
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec2 outMotion;

layout(set = 2, binding = 0) uniform sampler2D uTiles;

layout(set = 3, binding = 0) uniform Spread {
    vec4 size; // xy: tiles
};

void main() {
    const ivec2 tile = ivec2(gl_FragCoord.xy);
    vec2 longest = vec2(0.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const vec2 m = texelFetch(uTiles, clamp(tile + ivec2(x, y), ivec2(0), ivec2(size.xy) - 1), 0).rg;
            if (dot(m, m) > dot(longest, longest)) longest = m;
        }
    outMotion = longest;
}
