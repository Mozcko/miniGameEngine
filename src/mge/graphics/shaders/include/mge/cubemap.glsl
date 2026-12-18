// Cubemap helpers for compute shaders that write one face at a time (#364)
#ifndef MGE_CUBEMAP_GLSL
#define MGE_CUBEMAP_GLSL

// World direction through texel coordinate uv in [-1, 1] (row 0 = v = -1) of a cube face, in the Vulkan face
// order +X, -X, +Y, -Y, +Z, -Z: the inverse of the hardware lookup, so textureLod(cube, dir) reads this texel
vec3 cubeDirection(int face, vec2 uv) {
    vec3 d;
    if (face == 0) d = vec3(1.0, -uv.y, -uv.x);
    else if (face == 1) d = vec3(-1.0, -uv.y, uv.x);
    else if (face == 2) d = vec3(uv.x, 1.0, uv.y);
    else if (face == 3) d = vec3(uv.x, -1.0, -uv.y);
    else if (face == 4) d = vec3(uv.x, -uv.y, 1.0);
    else d = vec3(-uv.x, -uv.y, -1.0);
    return normalize(d);
}

// Direction through the centre of texel (x, y) of a size × size face
vec3 cubeTexelDirection(int face, ivec2 texel, float size) {
    vec2 uv = (vec2(texel) + 0.5) / size * 2.0 - 1.0;
    return cubeDirection(face, uv);
}

// Solid angle of that texel (exact for the square's centre, accurate to < 1 % for size ≥ 8)
float cubeTexelSolidAngle(ivec2 texel, float size) {
    vec2 uv = (vec2(texel) + 0.5) / size * 2.0 - 1.0;
    float r2 = 1.0 + dot(uv, uv);
    return 4.0 / (size * size * r2 * sqrt(r2));
}

#endif // MGE_CUBEMAP_GLSL
