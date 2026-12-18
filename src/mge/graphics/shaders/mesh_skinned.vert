#version 450
// Skinned mesh (#201): GpuVertex in slot 0 plus GpuSkinVertex (4 joints, 4 weights) in slot 1. Joint matrices
// come from a read-only storage buffer shared by every instance of the frame (JointPalette); skin.x is this
// instance's first joint, skin.y its joint count. Same outputs as mesh.vert, so mesh.frag lights it.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

layout(std430, set = 0, binding = 0) readonly buffer Joints {
    mat4 joints[];
};

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
    mat4 model;
    vec4 material; // x: procedural detail scale (per world unit), y: intensity (0 = no detail)
    uvec4 skin;    // x: first joint in the palette, y: joint count
    vec4 flash;    // rgb: colour, a: amount (0 = off)
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;
layout(location = 3) out vec3 outWorldNormal;
layout(location = 4) flat out vec2 outDetail;
layout(location = 5) flat out vec4 outFlash;

mat4 jointMatrix(uint index) {
    return joints[skin.x + min(index, skin.y - 1u)]; // Out-of-range indices clamp instead of reading garbage
}

void main() {
    const mat4 skinMatrix = inWeights.x * jointMatrix(inJoints.x) + inWeights.y * jointMatrix(inJoints.y) +
                            inWeights.z * jointMatrix(inJoints.z) + inWeights.w * jointMatrix(inJoints.w);
    vec4 world = model * (skinMatrix * vec4(inPosition, 1.0));
    gl_Position = viewProjection * world;
    outColor = inColor;
    outUv = inUv;
    outWorldPosition = world.xyz;
    outWorldNormal = mat3(model) * (mat3(skinMatrix) * inNormal); // Rigid joints: no inverse-transpose
    outDetail = material.xy;
    outFlash = flash;
}
