#version 450

// Depth of field (#408): a gather over a golden-angle disc on the HDR scene, before tonemapping. Each pixel's
// circle of confusion (CoC) grows with its distance outside the focal region. A tap contributes when its own
// blur reaches this pixel; taps behind an in-focus pixel only count as far as that pixel's blur, so sharp
// foreground edges don't get background bleeding over them.
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uScene;
layout(set = 2, binding = 1) uniform sampler2D uDepth;

layout(set = 3, binding = 0) uniform Dof {
    vec4 texel; // xy: 1 / scene size
    vec4 focus; // x: focal distance, y: focal region (half width), z: falloff, w: max blur radius (pixels)
    vec4 clip;  // x: near, y: far (perspective projection)
} uDof;

const int kTaps = 48;

float viewDistance(vec2 uv) {
    float d = textureLod(uDepth, uv, 0.0).r;
    float n = uDof.clip.x, f = uDof.clip.y;
    return n * f / max(f - d * (f - n), 1e-6);
}

float coc(float distance) {
    float outside = max(abs(distance - uDof.focus.x) - uDof.focus.y, 0.0);
    return clamp(outside / max(uDof.focus.z, 1e-4), 0.0, 1.0) * uDof.focus.w;
}

void main() {
    float centreDistance = viewDistance(inUv);
    float centreCoc = coc(centreDistance);
    vec3 centre = textureLod(uScene, inUv, 0.0).rgb;
    vec3 sum = centre;
    float weight = 1.0;
    float radius = uDof.focus.w;
    for (int i = 0; i < kTaps; ++i) {
        float r = sqrt((float(i) + 0.5) / float(kTaps)) * radius;
        float a = float(i) * 2.39996323; // Golden angle
        vec2 offset = vec2(cos(a), sin(a)) * r;
        vec2 uv = inUv + offset * uDof.texel.xy;
        float tapDistance = viewDistance(uv);
        float tapCoc = coc(tapDistance);
        // The tap's blur must reach us; a tap behind us is limited by our own blur
        float reach = tapDistance > centreDistance ? min(tapCoc, centreCoc) : tapCoc;
        float w = clamp(reach - r + 1.0, 0.0, 1.0);
        sum += textureLod(uScene, uv, 0.0).rgb * w;
        weight += w;
    }
    outColor = vec4(sum / weight, 1.0);
}
