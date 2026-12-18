#version 450

// SMAA 1x (#369), pass 2: blending weights. For each edge, search both ends (stopping at crossing edges),
// read the crossing edges there and look the coverage areas up in the area texture (orthogonal patterns;
// no diagonal or corner detection). Output: rg = areas for the top edge (this pixel upwards, the one above
// downwards), ba = the same for the left edge (this pixel leftwards, the left one rightwards).
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outWeights;

layout(set = 2, binding = 0) uniform sampler2D uEdges; // Nearest
layout(set = 2, binding = 1) uniform sampler2D uArea;  // Linear, 80 × 80
layout(set = 3, binding = 0) uniform Smaa {
    vec4 size;   // xy: width, height
    vec4 params; // y: max search steps
} uSmaa;

vec2 edgesAt(ivec2 p) {
    if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, ivec2(uSmaa.size.xy)))) return vec2(0.0);
    return texelFetch(uEdges, p, 0).rg;
}

vec2 area(vec2 distance, float e1, float e2) {
    vec2 coord = 16.0 * vec2(e1, e2) + sqrt(min(distance, vec2(225.0)));
    return textureLod(uArea, (coord + 0.5) / 80.0, 0.0).rg;
}

void main() {
    ivec2 p = ivec2(inUv * uSmaa.size.xy);
    vec2 e = edgesAt(p);
    int maxSteps = int(uSmaa.params.y);
    vec4 weights = vec4(0.0);
    if (e.g > 0.5) {
        // Top edge: walk left and right along it
        int left = 0, right = 0;
        for (int i = 1; i <= maxSteps; ++i) {
            ivec2 q = p + ivec2(-i, 0);
            if (edgesAt(q).g < 0.5) break;
            ivec2 boundary = q + ivec2(1, 0); // A crossing edge between q and the pixel after it ends the edge
            if (edgesAt(boundary).r > 0.5 || edgesAt(boundary + ivec2(0, -1)).r > 0.5) break;
            left = i;
        }
        for (int i = 1; i <= maxSteps; ++i) {
            ivec2 q = p + ivec2(i, 0);
            if (edgesAt(q).g < 0.5) break;
            if (edgesAt(q).r > 0.5 || edgesAt(q + ivec2(0, -1)).r > 0.5) break;
            right = i;
        }
        // Crossing edges at both ends: 3 below the edge (this pixel's side), 1 above, 4 both
        ivec2 a = p + ivec2(-left, 0), b = p + ivec2(right + 1, 0);
        float e1 = 3.0 * edgesAt(a).r + edgesAt(a + ivec2(0, -1)).r;
        float e2 = 3.0 * edgesAt(b).r + edgesAt(b + ivec2(0, -1)).r;
        weights.rg = area(vec2(left, right), e1, e2);
    }
    if (e.r > 0.5) {
        // Left edge: walk up and down along it
        int up = 0, down = 0;
        for (int i = 1; i <= maxSteps; ++i) {
            ivec2 q = p + ivec2(0, -i);
            if (edgesAt(q).r < 0.5) break;
            ivec2 boundary = q + ivec2(0, 1);
            if (edgesAt(boundary).g > 0.5 || edgesAt(boundary + ivec2(-1, 0)).g > 0.5) break;
            up = i;
        }
        for (int i = 1; i <= maxSteps; ++i) {
            ivec2 q = p + ivec2(0, i);
            if (edgesAt(q).r < 0.5) break;
            if (edgesAt(q).g > 0.5 || edgesAt(q + ivec2(-1, 0)).g > 0.5) break;
            down = i;
        }
        ivec2 a = p + ivec2(0, -up), b = p + ivec2(0, down + 1);
        float e1 = 3.0 * edgesAt(a).g + edgesAt(a + ivec2(-1, 0)).g;
        float e2 = 3.0 * edgesAt(b).g + edgesAt(b + ivec2(-1, 0)).g;
        weights.ba = area(vec2(up, down), e1, e2);
    }
    outWeights = weights;
}
