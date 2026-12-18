#version 450

// SMAA 1x (#369), pass 3: neighbourhood blending. Each pixel mixes with the neighbour across its strongest
// edge by the coverage the weights pass found (one bilinear fetch between the two pixels).
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uColor;   // Linear
layout(set = 2, binding = 1) uniform sampler2D uWeights; // Nearest
layout(set = 3, binding = 0) uniform Smaa {
    vec4 size; // xy: width, height; zw: 1 / size
    vec4 params;
} uSmaa;

vec4 weightsAt(ivec2 p) {
    if (any(greaterThanEqual(p, ivec2(uSmaa.size.xy)))) return vec4(0.0);
    return texelFetch(uWeights, p, 0);
}

void main() {
    ivec2 p = ivec2(inUv * uSmaa.size.xy);
    vec2 uv = (vec2(p) + 0.5) * uSmaa.size.zw;
    vec4 own = weightsAt(p);
    // x: towards the right pixel, y: towards the pixel below, z: towards the left, w: towards the top
    vec4 a = vec4(weightsAt(p + ivec2(1, 0)).a, weightsAt(p + ivec2(0, 1)).g, own.b, own.r);
    if (dot(a, vec4(1.0)) < 1e-5) {
        outColor = vec4(texelFetch(uColor, p, 0).rgb, 1.0);
        return;
    }
    bool horizontal = max(a.x, a.z) > max(a.y, a.w);
    vec4 offset = horizontal ? vec4(a.x, 0.0, -a.z, 0.0) : vec4(0.0, a.y, 0.0, -a.w);
    vec2 weight = horizontal ? a.xz : a.yw;
    weight /= weight.x + weight.y;
    vec3 color = weight.x * textureLod(uColor, uv + offset.xy * uSmaa.size.zw, 0.0).rgb +
                 weight.y * textureLod(uColor, uv + offset.zw * uSmaa.size.zw, 0.0).rgb;
    outColor = vec4(color, 1.0);
}
