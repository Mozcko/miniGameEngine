#version 450
#extension GL_GOOGLE_include_directive : require
#include "mge/post.glsl"

// Custom post pass of the postfx example (#215): CRT look – barrel curvature, RGB scanlines and a slight
// chromatic offset. params[0].x = curvature, params[0].y = scanline strength.
void main() {
    vec2 centered = inUv * 2.0 - 1.0;
    centered *= 1.0 + uPost.params[0].x * dot(centered, centered);
    vec2 uv = centered * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    float shift = 0.6 * uPost.resolution.z;
    vec3 color = vec3(texture(uInput, uv + vec2(shift, 0.0)).r, texture(uInput, uv).g,
                      texture(uInput, uv - vec2(shift, 0.0)).b);
    float line = 0.5 + 0.5 * sin(uv.y * uPost.resolution.y * 3.14159);
    color *= mix(1.0, 0.65 + 0.35 * line, uPost.params[0].y);
    outColor = vec4(color * 1.1, 1.0);
}
