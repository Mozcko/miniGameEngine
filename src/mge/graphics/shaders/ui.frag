#version 450
#extension GL_GOOGLE_include_directive : require
// 2D UI (#42): texture × color, or text
#define MGE_TEXT_BINDING 0
#include "mge/text.glsl"

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;

layout(set = 2, binding = 0) uniform sampler2D image;

layout(location = 0) out vec4 outColor;

void main() {
    outColor = texel2D(image, inUv) * inColor;
}
