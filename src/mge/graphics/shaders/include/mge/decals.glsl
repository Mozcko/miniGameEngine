// Decals (#524): what DecalSet puts on a surface before it is lit. After mge/lighting.glsl, with
// MGE_LOCAL_LIGHTS: it finds them like the lights, with a list for each cluster of the view.
#ifndef MGE_DECALS_GLSL
#define MGE_DECALS_GLSL

struct DecalData {
    vec4 boxX; // Rows of world to box, where x, y and z are in [-0.5, 0.5]
    vec4 boxY;
    vec4 boxZ;
    vec4 color;
    vec4 params;  // x: layer, y: normal scale, z, w: cosines of the angles where it ends and starts to fade
    vec4 surface; // Roughness, metallic, emissive, albedo strength
};

layout(set = 2, binding = 9) uniform sampler2DArray decalColor;    // Premultiplied by its alpha
layout(set = 2, binding = 10) uniform sampler2DArray decalSurface; // Normal xy, roughness, metallic
layout(std430, set = 2, binding = 17) readonly buffer DecalList {
    DecalData decals[];
};
layout(std430, set = 2, binding = 18) readonly buffer DecalClusters {
    uint decalClusters[];
};

// faceNormal: of the mesh, without a normal map. The rest is the surface, which they change; glow: light
// that it gives off
void applyDecals(vec3 worldPosition, vec3 faceNormal, inout vec3 albedo, inout vec3 normal, inout float metallic,
                 inout float roughness, inout vec3 glow) {
    uint first;
    vec3 dx = dFdx(worldPosition); // Not after a return that only some pixels take
    vec3 dy = dFdy(worldPosition);
    if (!clusterAround(worldPosition, decalSlices, first)) return;
    uint count = min(decalClusters[first], MGE_MAX_CLUSTER_LIGHTS);
    vec4 p = vec4(worldPosition, 1.0);
    for (uint i = 0u; i < count; ++i) {
        uint pair = decalClusters[first + 1u + i / 2u];
        uint index = (i & 1u) == 0u ? pair & 0xffffu : pair >> 16u;
        vec3 box = vec3(dot(decals[index].boxX, p), dot(decals[index].boxY, p), dot(decals[index].boxZ, p));
        if (any(greaterThan(abs(box), vec3(0.5)))) continue;
        vec4 params = decals[index].params;
        vec3 axisX = decals[index].boxX.xyz;
        vec3 axisY = decals[index].boxY.xyz;
        float facing = dot(faceNormal, normalize(decals[index].boxZ.xyz));
        float amount = decals[index].color.a * smoothstep(params.z, params.w, facing);
        if (amount <= 0.0) continue;

        vec3 uv = vec3(box.xy + 0.5, params.x);
        vec2 uvDx = vec2(dot(axisX, dx), dot(axisY, dx));
        vec2 uvDy = vec2(dot(axisX, dy), dot(axisY, dy));
        vec4 color = textureGrad(decalColor, uv, uvDx, uvDy) * amount;
        if (color.a <= 0.0) continue;
        vec4 detail = textureGrad(decalSurface, uv, uvDx, uvDy);
        vec4 surface = decals[index].surface;
        color.rgb *= decals[index].color.rgb;
        albedo = mix(albedo, albedo * (1.0 - color.a) + color.rgb, surface.w);
        glow = glow * (1.0 - color.a * surface.w) + color.rgb * surface.z;
        roughness = mix(roughness, clamp(detail.z * surface.x, 0.0, 1.0), color.a);
        metallic = mix(metallic, clamp(detail.w * surface.y, 0.0, 1.0), color.a);
        if (params.y != 0.0) {
            // Bends the normal that the surface already has, so its own bumps stay visible
            vec2 bend = detail.xy * 2.0 - 1.0;
            float up = sqrt(max(1.0 - dot(bend, bend), 0.0));
            bend *= params.y;
            vec3 right = normalize(axisX);
            vec3 top = normalize(axisY);
            vec3 bent = (right - normal * dot(normal, right)) * bend.x + (top - normal * dot(normal, top)) * bend.y +
                        normal * max(up, 0.05);
            normal = normalize(mix(normal, normalize(bent), color.a));
        }
    }
}

#endif // MGE_DECALS_GLSL
