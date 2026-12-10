#version 450
#extension GL_GOOGLE_include_directive : require
#include "mge/post.glsl"

// Custom post pass for the tests (#215): inverts the colour, mixed by params[0].x
void main() {
    vec3 c = texture(uInput, inUv).rgb;
    outColor = vec4(mix(c, 1.0 - c, uPost.params[0].x), 1.0);
}
