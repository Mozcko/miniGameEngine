#version 450
// Instanced meshes (#214): GpuVertex attributes + one MeshInstance per instance from a read-only storage buffer
// (InstanceBuffer). Same outputs as mesh.vert, so the mesh fragment shaders (lighting, local lights) apply.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;

struct Instance {
    mat4 model;
    vec4 tint;
    vec4 custom;
};
layout(std430, set = 0, binding = 0) readonly buffer Instances {
    Instance instances[];
};

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
    vec4 material; // x: procedural detail scale, y: intensity
    uvec4 range;   // x: first instance of this draw
    vec4 flash;    // rgb: colour, a: amount (0 = off)
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;
layout(location = 3) out vec3 outWorldNormal;
layout(location = 4) flat out vec2 outDetail;
layout(location = 5) flat out vec4 outFlash;

void main() {
    Instance instance = instances[range.x + uint(gl_InstanceIndex)];
    vec4 world = instance.model * vec4(inPosition, 1.0);
    gl_Position = viewProjection * world;
    outColor = inColor * instance.tint;
    outUv = inUv;
    outWorldPosition = world.xyz;
    outWorldNormal = mat3(instance.model) * inNormal; // Uniform scale, like mesh.vert
    outDetail = material.xy;
    outFlash = flash;
}
