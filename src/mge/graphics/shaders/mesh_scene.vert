#version 450
#extension GL_GOOGLE_include_directive : require

// Meshes of a GpuScene (#521): the object comes from the list of those that are drawn, its material from a
// table. Otherwise like mesh.vert.
#include "mge/gpu_scene.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;
layout(location = 4) in uint inObject;

layout(std430, set = 0, binding = 0) readonly buffer Objects {
    SceneObject objects[];
};
layout(std430, set = 0, binding = 1) readonly buffer Materials {
    SceneMaterial materials[];
};

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;
layout(location = 3) out vec3 outWorldNormal;
layout(location = 4) flat out vec2 outDetail;
layout(location = 5) flat out vec4 outFlash;
layout(location = 6) flat out vec4 outPbr;
layout(location = 7) flat out vec4 outEmissive;

void main() {
    mat4 model = objects[inObject].model;
    SceneMaterial material = materials[objects[inObject].material.x];
    vec4 world = model * vec4(inPosition, 1.0);
    gl_Position = viewProjection * world;
    outColor = inColor;
    outUv = inUv;
    outWorldPosition = world.xyz;
    outWorldNormal = mat3(model) * inNormal; // Uniform scale, like mesh.vert
    outDetail = material.detail.xy;
    outFlash = material.flash;
    outPbr = material.pbr;
    outEmissive = material.emissive;
}
