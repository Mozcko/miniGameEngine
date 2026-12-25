#version 450
#extension GL_GOOGLE_include_directive : require
#define MGE_POST_DEPTH
#include "mge/post.glsl"

// HDR depth pass for the tests (#408): paints everything farther than params[0].x view units red
void main() {
    vec3 c = texture(uInput, inUv).rgb;
    outColor = vec4(mgeLinearDepth(inUv) > uPost.params[0].x ? vec3(4.0, 0.0, 0.0) : c, 1.0);
}
