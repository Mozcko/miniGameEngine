#version 450

// Fullscreen triangle for post-processing passes (#215). outUv: (0, 0) = top-left of the source texture
// (SDL GPU textures are top-down; NDC is Y up).
const vec2 kPositions[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));

layout(location = 0) out vec2 outUv;

void main() {
    vec2 pos = kPositions[gl_VertexIndex];
    outUv = vec2(pos.x * 0.5 + 0.5, 0.5 - pos.y * 0.5);
    gl_Position = vec4(pos, 0.0, 1.0);
}
