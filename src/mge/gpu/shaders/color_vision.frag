#version 450

// Colour blindness, simulated or corrected (#535): the matrix of colorVisionMatrix() on linear light. The same as
// applyColorVision() in ColorVision.cpp: change them together
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uSource;
layout(set = 3, binding = 0) uniform Vision {
    vec4 columns[3];
} uVision;

void main() {
    vec4 color = texture(uSource, inUv);
    vec3 light = pow(max(color.rgb, vec3(0.0)), vec3(2.2));
    light = uVision.columns[0].xyz * light.r + uVision.columns[1].xyz * light.g + uVision.columns[2].xyz * light.b;
    outColor = vec4(pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.2)), color.a);
}
