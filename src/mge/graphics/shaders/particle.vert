#version 450
// Particles (#213): camera-facing quads built on the CPU (GpuVertex layout; normal unused)
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;

layout(set = 1, binding = 0) uniform Camera {
    mat4 viewProjection;
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outWorldPosition;

void main() {
    gl_Position = viewProjection * vec4(inPosition, 1.0);
    outColor = inColor;
    outUv = inUv;
    outWorldPosition = inPosition;
}
