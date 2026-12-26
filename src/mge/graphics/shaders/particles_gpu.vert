#version 450
#extension GL_GOOGLE_include_directive : require

// Particles on the GPU (#522): camera-facing quads without vertex buffers, like those that ParticleRenderer
// builds. Shares particle.frag.
#include "mge/particles.glsl"

layout(std430, set = 0, binding = 0) readonly buffer Particles {
    GpuParticle particles[];
};
layout(std430, set = 0, binding = 1) readonly buffer Order {
    uvec2 order[];
};
layout(set = 1, binding = 0) uniform Draw {
    mat4 viewProjection;
    uvec4 range;     // x: first slot, y: capacity, w: 1 = sorted
    uvec4 sheet;     // xy: columns and rows, z: frames
    uvec4 keys;      // x: of the colour, y: of the size
    vec4 origin;     // xyz, w: 1 = the particles are in world space
    vec4 rotation;
    vec4 right;
    vec4 up;
    vec4 colorTimes;
    vec4 colors[4];
    vec4 sizeTimes;
    vec4 sizes;
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;

// Which key follows t, and how far it is on the way to it (ParticleCurve::evaluate)
int keyAfter(vec4 times, uint count, float t, out float along) {
    along = 0.0;
    if (t <= times[0] || count <= 1u) return 0;
    for (int i = 1; i < int(count); ++i) {
        if (t <= times[i]) {
            float span = times[i] - times[i - 1];
            along = span > 0.0 ? (t - times[i - 1]) / span : 1.0;
            return i;
        }
    }
    return int(count) - 1 + 4; // Behind the last one
}

const vec2 kCorners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

void main() {
    uint index = uint(gl_VertexIndex) / 6u;
    vec2 corner = kCorners[uint(gl_VertexIndex) % 6u];
    if (range.w != 0u) index = order[index].y;
    GpuParticle p = particles[particleSlot(range.x, index, range.y)];
    float t = p.positionAge.w / p.velocityLife.w;

    float along;
    int key = keyAfter(colorTimes, keys.x, t, along);
    vec4 color = key >= 4 ? colors[key - 4] : key == 0 ? colors[0] : mix(colors[key - 1], colors[key], along);
    key = keyAfter(sizeTimes, keys.y, t, along);
    float scale = key >= 4 ? sizes[key - 4] : key == 0 ? sizes[0] : mix(sizes[key - 1], sizes[key], along);
    float halfSize = p.look.x * scale * 0.5;

    outColor = color;
    outUv = vec2(0.0);
    outWorldPosition = vec3(0.0);
    if (!(t < 1.0) || halfSize <= 0.0 || color.a <= 0.0) { // Dead or invisible: a quad without a size
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    vec3 center = p.positionAge.xyz;
    if (origin.w < 0.5) center = origin.xyz + rotateBy(rotation, center);
    float c = cos(p.look.y);
    float s = sin(p.look.y);
    vec3 side = (right.xyz * c + up.xyz * s) * halfSize;
    vec3 above = (up.xyz * c - right.xyz * s) * halfSize;
    outWorldPosition = center + side * corner.x + above * corner.y;
    gl_Position = viewProjection * vec4(outWorldPosition, 1.0);

    uint frame = min(uint(t * float(sheet.z)), sheet.z - 1u) % (sheet.x * sheet.y);
    vec2 cell = 1.0 / vec2(sheet.xy);
    vec2 uv = vec2(float(frame % sheet.x) * cell.x, 1.0 - float(frame / sheet.x + 1u) * cell.y);
    outUv = uv + cell * (corner * 0.5 + 0.5);
}
