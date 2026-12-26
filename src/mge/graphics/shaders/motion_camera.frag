#version 450
// Motion vectors of what stands still in the world (#523): only the camera moved, so the depth is enough
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec2 outMotion;

layout(set = 2, binding = 0) uniform sampler2D uDepth;

layout(set = 3, binding = 0) uniform Camera {
    mat4 toPrevious; // From the image that was drawn to the last one, without jitter
    vec4 jitter;     // xy: of the image that was drawn
};

void main() {
    const vec2 ndc = vec2(inUv.x * 2.0 - 1.0, 1.0 - inUv.y * 2.0);
    const vec4 before = toPrevious * vec4(ndc, textureLod(uDepth, inUv, 0.0).r, 1.0);
    outMotion = before.w <= 1e-6 ? vec2(2.0) : (ndc - jitter.xy - before.xy / before.w) * vec2(0.5, -0.5);
}
