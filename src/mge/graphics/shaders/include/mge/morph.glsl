// Morph targets (#368): weighted position/normal deltas read from a vertex storage buffer. The including
// shader defines MGE_MORPH_BINDING (its storage buffer slot in set 0) and, in its uniform block:
//   uvec4 morph;           // x: active targets (<= 8), y: vertex count of the mesh
//   uvec4 morphTargets[2]; // target index of each active slot
//   vec4 morphWeights[2];  // its weight
// Buffer layout: per target, per vertex, two vec4 (position delta, normal delta).
layout(std430, set = 0, binding = MGE_MORPH_BINDING) readonly buffer MorphDeltas {
    vec4 morphDeltas[];
};

void applyMorph(inout vec3 position, inout vec3 normal) {
    const uint v = uint(gl_VertexIndex);
    vec3 n = normal;
    for (uint i = 0u; i < morph.x; ++i) {
        const uint target = morphTargets[i >> 2u][i & 3u];
        const float weight = morphWeights[i >> 2u][i & 3u];
        const uint base = (target * morph.y + v) * 2u;
        position += weight * morphDeltas[base].xyz;
        n += weight * morphDeltas[base + 1u].xyz;
    }
    const float len = length(n);
    normal = len > 1e-6 ? n / len : normal;
}
