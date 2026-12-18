#version 450
// Skinned instancing (#214): many copies of a skinned mesh in one draw, each with its own pose and transform.
// Instance i uses the palette joints [skin.x + i * skin.y, …) (JointPalette::add one pose per instance, in
// instance order) and InstanceBuffer entry range.x + i (model, tint). Same outputs as mesh.vert.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

layout(std430, set = 0, binding = 0) readonly buffer Joints {
    mat4 joints[];
};

struct Instance {
    mat4 model;
    vec4 tint;
    vec4 custom;
};
layout(std430, set = 0, binding = 1) readonly buffer Instances {
    Instance instances[];
};

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
    vec4 material; // x: procedural detail scale, y: intensity
    uvec4 range;   // x: first instance
    uvec4 skin;    // x: first joint of instance 0, y: joints per instance
    vec4 flash;    // rgb: colour, a: amount (0 = off)
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;
layout(location = 3) out vec3 outWorldNormal;
layout(location = 4) flat out vec2 outDetail;
layout(location = 5) flat out vec4 outFlash;

mat4 jointMatrix(uint base, uint index) {
    return joints[base + min(index, skin.y - 1u)]; // Out-of-range indices clamp instead of reading garbage
}

void main() {
    const Instance instance = instances[range.x + uint(gl_InstanceIndex)];
    const uint base = skin.x + uint(gl_InstanceIndex) * skin.y;
    const mat4 skinMatrix =
        inWeights.x * jointMatrix(base, inJoints.x) + inWeights.y * jointMatrix(base, inJoints.y) +
        inWeights.z * jointMatrix(base, inJoints.z) + inWeights.w * jointMatrix(base, inJoints.w);
    vec4 world = instance.model * (skinMatrix * vec4(inPosition, 1.0));
    gl_Position = viewProjection * world;
    outColor = inColor * instance.tint;
    outUv = inUv;
    outWorldPosition = world.xyz;
    outWorldNormal = mat3(instance.model) * (mat3(skinMatrix) * inNormal);
    outDetail = material.xy;
    outFlash = flash;
}
