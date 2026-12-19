#version 450
#extension GL_GOOGLE_include_directive : require
#include "mge/post.glsl"

// A game's own post pass, compiled with mge_add_shaders: it checks that a consumer can build shaders (#455)
void main() {
    outColor = vec4(texture(uInput, inUv).rgb * uPost.params[0].rgb, 1.0);
}
