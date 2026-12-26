#version 450
// Which way a moving mesh went on the image since the last frame, in fractions of its size (#523)
layout(location = 0) in vec4 inNow;
layout(location = 1) in vec4 inBefore;
layout(location = 2) in vec2 inUv;
layout(location = 3) in float inAlpha;
layout(location = 0) out vec2 outMotion;

layout(set = 2, binding = 0) uniform sampler2D albedo;

void main() {
    if (texture(albedo, inUv).a * inAlpha < 0.5) discard;
    outMotion = inBefore.w <= 1e-6 ? vec2(2.0)
                                   : (inNow.xy / inNow.w - inBefore.xy / inBefore.w) * vec2(0.5, -0.5);
}
