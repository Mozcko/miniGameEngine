#version 450
#extension GL_GOOGLE_include_directive : require

// Terrain (#525): up to eight materials, blended by the weights of a SplatMap, then lit like a mesh
// (mge/mesh_shading.glsl), with the same resources in the same slots. In place of those of a material:
// 0 colours, 2 normals, roughness and metallic (both with a layer for each material), 3 weights, 4 normals of
// the ground.
layout(set = 2, binding = 0) uniform sampler2DArray layerColor;
layout(set = 2, binding = 2) uniform sampler2DArray layerSurface; // Normal xy, roughness, metallic
layout(set = 2, binding = 3) uniform sampler2DArray splat;        // 4 weights in each of 2 layers
layout(set = 2, binding = 4) uniform sampler2D normals;           // x and z of the normal

#define MGE_LOCAL_LIGHTS
#define MGE_SHADOWS
#define MGE_ENVIRONMENT
#define MGE_REFLECTIONS
#define MGE_FOG_VOLUME_BINDING 14
#include "mge/lighting.glsl"
#include "mge/decals.glsl"
#include "mge/value_noise.glsl"

struct Layer {
    vec4 color;   // rgb, w: 1 / size of a tile
    vec4 surface; // Roughness, metallic, normal scale (0: no map), 1 = also from the sides
};
layout(set = 3, binding = 3) uniform Ground {
    vec4 normalUv; // Local xz * xy + zw
    vec4 splatUv;
    vec4 options;  // x: flags (1 PBR, 8 without decals), y: variation, z: 1 / its size
    Layer layers[8];
};

layout(location = 0) in vec3 inWorldPosition;
layout(location = 1) in vec3 inLocalPosition;
layout(location = 0) out vec4 outColor;

struct Ground3 {
    vec3 color;
    vec2 rough; // Roughness, metallic
    vec3 bend;  // Of the normal
};

// A layer seen along one axis: right and up are where its picture points
void addPlane(inout Ground3 sum, int i, float amount, vec3 right, vec3 up, vec3 position, vec3 dx, vec3 dy) {
    float scale = layers[i].color.w;
    vec3 uv = vec3(vec2(dot(position, right), dot(position, up)) * scale, float(i));
    vec2 uvDx = vec2(dot(dx, right), dot(dx, up)) * scale;
    vec2 uvDy = vec2(dot(dy, right), dot(dy, up)) * scale;
    sum.color += textureGrad(layerColor, uv, uvDx, uvDy).rgb * layers[i].color.rgb * amount;
    vec4 detail = textureGrad(layerSurface, uv, uvDx, uvDy);
    sum.rough += detail.zw * layers[i].surface.xy * amount;
    vec2 bend = (detail.xy * 2.0 - 1.0) * layers[i].surface.z;
    sum.bend += (right * bend.x + up * bend.y) * amount;
}

void main() {
    vec2 slope = texture(normals, inLocalPosition.xz * normalUv.xy + normalUv.zw).xy;
    vec3 n = normalize(vec3(slope.x, sqrt(max(1.0 - dot(slope, slope), 1e-4)), slope.y));
    vec3 faceNormal = n;
    vec3 dx = dFdx(inLocalPosition);
    vec3 dy = dFdy(inLocalPosition);

    vec2 splatAt = inLocalPosition.xz * splatUv.xy + splatUv.zw;
    vec4 weights[2] = vec4[2](texture(splat, vec3(splatAt, 0.0)), texture(splat, vec3(splatAt, 1.0)));
    float total = max(dot(weights[0], vec4(1.0)) + dot(weights[1], vec4(1.0)), 1e-3);

    // From the sides only what is steep: sharp transitions, or everything would be blurred
    vec3 facing = pow(abs(n), vec3(6.0));
    facing /= facing.x + facing.y + facing.z;

    Ground3 sum = Ground3(vec3(0.0), vec2(0.0), vec3(0.0));
    for (int i = 0; i < 8; ++i) {
        float amount = weights[i / 4][i % 4] / total;
        if (amount < 0.004) continue;
        bool sides = layers[i].surface.w > 0.5;
        float top = sides ? facing.y : 1.0;
        if (top > 0.01)
            addPlane(sum, i, amount * top, vec3(1, 0, 0), vec3(0, 0, -1), inLocalPosition, dx, dy);
        if (sides && facing.x > 0.01)
            addPlane(sum, i, amount * facing.x, vec3(0, 0, n.x > 0.0 ? -1 : 1), vec3(0, 1, 0), inLocalPosition,
                     dx, dy);
        if (sides && facing.z > 0.01)
            addPlane(sum, i, amount * facing.z, vec3(n.z > 0.0 ? 1 : -1, 0, 0), vec3(0, 1, 0), inLocalPosition,
                     dx, dy);
    }
    if (options.y > 0.0) {
        vec3 p = inLocalPosition * options.z;
        float noise = valueNoise(p) * 0.6 + valueNoise(p * 3.1) * 0.4;
        sum.color *= 1.0 + (noise - 0.5) * 2.0 * options.y;
    }
    n = normalize(n + sum.bend - n * dot(n, sum.bend));

    int flags = int(options.x + 0.5);
    vec3 color = sum.color;
    float roughness = clamp(sum.rough.x, 0.0, 1.0);
    float metallic = clamp(sum.rough.y, 0.0, 1.0);
    vec3 glow = vec3(0.0);
    if ((flags & 8) == 0) applyDecals(inWorldPosition, faceNormal, color, n, metallic, roughness, glow);

    vec3 lit;
    if ((flags & 1) != 0)
        lit = calculatePbrLighting(PbrSurface(color, n, metallic, roughness, 1.0), inWorldPosition);
    else
        lit = calculateLighting(color, n, inWorldPosition, 1.0);
    outColor = vec4(applyFog(lit + glow, inWorldPosition), 1.0);
}
