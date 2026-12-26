// The vertex shader of the motion vectors (#523): where a vertex is now and where it was in the last frame. The
// including shader defines MGE_MOTION_SKINNED and/or MGE_MOTION_MORPHED.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;
#ifdef MGE_MOTION_SKINNED
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;
#endif

#ifdef MGE_MOTION_SKINNED
layout(std430, set = 0, binding = 0) readonly buffer Joints {
    mat4 joints[]; // Of this frame and of the last one
};
#define MGE_MOTION_DELTAS 1
#else
#define MGE_MOTION_DELTAS 0
#endif
#ifdef MGE_MOTION_MORPHED
layout(std430, set = 0, binding = MGE_MOTION_DELTAS) readonly buffer MorphDeltas {
    vec4 morphDeltas[]; // As in morph.glsl
};
#endif

layout(set = 1, binding = 0) uniform Motion {
    mat4 viewProjection; // The one the scene was drawn with
    mat4 model;
    mat4 previous; // The model and the camera of the last frame, without jitter
    vec4 jitter;   // xy: in viewProjection
    uvec4 skin;    // First joint now, first joint before, how many
    uvec4 morph;   // Active targets now, active targets before, vertices of the mesh
    uvec4 morphTargets[4]; // Two for now, two for before
    vec4 morphWeights[4];
};

layout(location = 0) out vec4 outNow;
layout(location = 1) out vec4 outBefore;
layout(location = 2) out vec2 outUv;
layout(location = 3) out float outAlpha;

#ifdef MGE_MOTION_MORPHED
vec3 morphed(vec3 position, uint first, uint count) {
    for (uint i = 0u; i < count; ++i) {
        const uint slot = first + (i >> 2u);
        const uint base = (morphTargets[slot][i & 3u] * morph.z + uint(gl_VertexIndex)) * 2u;
        position += morphWeights[slot][i & 3u] * morphDeltas[base].xyz;
    }
    return position;
}
#endif

#ifdef MGE_MOTION_SKINNED
mat4 jointMatrix(uint first, uint index) {
    return joints[first + min(index, skin.z - 1u)];
}
mat4 skinMatrix(uint first) {
    return inWeights.x * jointMatrix(first, inJoints.x) + inWeights.y * jointMatrix(first, inJoints.y) +
           inWeights.z * jointMatrix(first, inJoints.z) + inWeights.w * jointMatrix(first, inJoints.w);
}
#endif

void main() {
    vec3 now = inPosition;
    vec3 before = inPosition;
#ifdef MGE_MOTION_MORPHED
    now = morphed(now, 0u, morph.x);
    before = morphed(before, 2u, morph.y);
#endif
#ifdef MGE_MOTION_SKINNED
    vec4 world = model * (skinMatrix(skin.x) * vec4(now, 1.0));
    outBefore = previous * (skinMatrix(skin.y) * vec4(before, 1.0));
#else
    vec4 world = model * vec4(now, 1.0);
    outBefore = previous * vec4(before, 1.0);
#endif
    gl_Position = viewProjection * world;
    outNow = gl_Position - vec4(jitter.xy * gl_Position.w, 0.0, 0.0);
    outUv = inUv;
    outAlpha = inColor.a;
}
