#version 450
// Shadow pass for cutout meshes (#211): leaves and plants cast shadows with holes (alpha test)
layout(set = 2, binding = 0) uniform sampler2D albedo;

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;

void main() {
    if (texture(albedo, inUv).a * inColor.a < 0.5) discard;
}
