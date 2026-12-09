#version 450
// Particles (#213): texture × colour, unlit. Additive pipelines add the result, alpha pipelines blend it.
layout(set = 2, binding = 0) uniform sampler2D particleTexture;

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;
layout(location = 0) out vec4 outColor;

void main() {
    outColor = texture(particleTexture, inUv) * inColor;
}
