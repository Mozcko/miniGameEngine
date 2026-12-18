#version 450

// SMAA 1x (#369), pass 1: luma edge detection with local contrast adaptation (Jimenez et al. 2012).
// Output: r = edge on the pixel's left side, g = edge on its top side.
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outEdges;

layout(set = 2, binding = 0) uniform sampler2D uColor;
layout(set = 3, binding = 0) uniform Smaa {
    vec4 size;   // xy: width, height
    vec4 params; // x: threshold
} uSmaa;

float lumaAt(ivec2 p) {
    p = clamp(p, ivec2(0), ivec2(uSmaa.size.xy) - 1);
    return dot(texelFetch(uColor, p, 0).rgb, vec3(0.2126, 0.7152, 0.0722));
}

void main() {
    ivec2 p = ivec2(inUv * uSmaa.size.xy);
    float l = lumaAt(p);
    float left = lumaAt(p + ivec2(-1, 0)), top = lumaAt(p + ivec2(0, -1));
    vec2 delta = abs(l - vec2(left, top));
    vec2 edges = step(vec2(uSmaa.params.x), delta);
    if (edges.x + edges.y == 0.0) {
        outEdges = vec4(0.0);
        return;
    }
    // Local contrast adaptation: drop edges much weaker than their neighbours' (avoids double edges)
    vec2 maxDelta = max(delta, abs(l - vec2(lumaAt(p + ivec2(1, 0)), lumaAt(p + ivec2(0, 1)))));
    maxDelta = max(maxDelta, abs(vec2(left, top) - vec2(lumaAt(p + ivec2(-2, 0)), lumaAt(p + ivec2(0, -2)))));
    float finalDelta = max(maxDelta.x, maxDelta.y);
    edges *= step(finalDelta, 2.0 * delta);
    outEdges = vec4(edges, 0.0, 0.0);
}
