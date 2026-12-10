#version 450

// FXAA (#215): luma-based edge detection and a short search along the edge (FXAA 3.11 "quality" simplified)
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uSource;
layout(set = 3, binding = 0) uniform Fxaa {
    vec4 texel; // xy: 1 / size
} uFxaa;

float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
float lumaAt(vec2 uv) { return luma(texture(uSource, uv).rgb); }

void main() {
    vec2 t = uFxaa.texel.xy;
    vec3 center = texture(uSource, inUv).rgb;
    float m = luma(center);
    float n = lumaAt(inUv + vec2(0, -t.y)), s = lumaAt(inUv + vec2(0, t.y));
    float w = lumaAt(inUv + vec2(-t.x, 0)), e = lumaAt(inUv + vec2(t.x, 0));
    float lo = min(m, min(min(n, s), min(w, e)));
    float hi = max(m, max(max(n, s), max(w, e)));
    float range = hi - lo;
    if (range < max(0.0312, hi * 0.125)) {
        outColor = vec4(center, 1.0);
        return;
    }
    float nw = lumaAt(inUv + vec2(-t.x, -t.y)), ne = lumaAt(inUv + vec2(t.x, -t.y));
    float sw = lumaAt(inUv + vec2(-t.x, t.y)), se = lumaAt(inUv + vec2(t.x, t.y));

    // Sub-pixel blend amount
    float average = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    float subpixel = clamp(abs(average - m) / range, 0.0, 1.0);
    subpixel = smoothstep(0.0, 1.0, subpixel);
    subpixel = subpixel * subpixel * 0.75;

    // Edge orientation
    float horizontal = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m) + abs(sw + se - 2.0 * s);
    float vertical = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m) + abs(ne + se - 2.0 * e);
    bool isHorizontal = horizontal >= vertical;
    float stepLength = isHorizontal ? t.y : t.x;
    float lumaA = isHorizontal ? n : w;
    float lumaB = isHorizontal ? s : e;
    float gradientA = abs(lumaA - m), gradientB = abs(lumaB - m);
    if (gradientA < gradientB) stepLength = -stepLength;
    float edgeLuma = 0.5 * (m + (gradientA >= gradientB ? lumaA : lumaB));
    float gradient = 0.25 * max(gradientA, gradientB);

    vec2 uvEdge = inUv;
    if (isHorizontal) uvEdge.y -= stepLength * 0.5;
    else uvEdge.x -= stepLength * 0.5;
    vec2 edgeStep = isHorizontal ? vec2(t.x, 0.0) : vec2(0.0, t.y);

    // Search both ends of the edge
    const float kSteps[8] = float[](1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0);
    vec2 uvP = uvEdge + edgeStep, uvN = uvEdge - edgeStep;
    float deltaP = lumaAt(uvP) - edgeLuma, deltaN = lumaAt(uvN) - edgeLuma;
    bool doneP = abs(deltaP) >= gradient, doneN = abs(deltaN) >= gradient;
    for (int i = 1; i < 8 && !(doneP && doneN); ++i) {
        if (!doneP) {
            uvP += edgeStep * kSteps[i];
            deltaP = lumaAt(uvP) - edgeLuma;
            doneP = abs(deltaP) >= gradient;
        }
        if (!doneN) {
            uvN -= edgeStep * kSteps[i];
            deltaN = lumaAt(uvN) - edgeLuma;
            doneN = abs(deltaN) >= gradient;
        }
    }
    float distP = isHorizontal ? uvP.x - inUv.x : uvP.y - inUv.y;
    float distN = isHorizontal ? inUv.x - uvN.x : inUv.y - uvN.y;
    bool nearestIsN = distN < distP;
    float nearest = min(distN, distP);
    bool centerSmaller = m < edgeLuma;
    bool correct = ((nearestIsN ? deltaN : deltaP) < 0.0) != centerSmaller;
    float edgeBlend = correct ? 0.5 - nearest / (distP + distN) : 0.0;
    float blend = max(edgeBlend, subpixel);

    vec2 uv = inUv;
    if (isHorizontal) uv.y += blend * stepLength;
    else uv.x += blend * stepLength;
    outColor = vec4(texture(uSource, uv).rgb, 1.0);
}
