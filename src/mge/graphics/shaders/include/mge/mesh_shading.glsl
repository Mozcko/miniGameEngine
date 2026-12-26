// Fragment shader body shared by mesh.frag and mesh_cutout.frag (MGE_CUTOUT): base colour = texture × vertex
// colour, procedural detail (#34), material (#363: normal map, occlusion, emissive, Lambert or PBR shading,
// double-sided), lighting and fog, flash.
// Samplers (set 2): 0 albedo, 1 shadow map, 2 metallic-roughness, 3 normal, 4 occlusion, 5 emissive
// (MeshRenderer binds a 1×1 white texture for any that is missing), 6-8 environment (#364), 9-10 decals.
// Storage buffers (set 2): 11 local lights, 12 their clusters (#520), 13 decals, 14 their clusters (#524).
// Uniforms (set 3): 0 Lighting, 1 LocalLights, 2 Shadows, 3 Material.
#ifndef MGE_MESH_SHADING_GLSL
#define MGE_MESH_SHADING_GLSL

layout(set = 2, binding = 0) uniform sampler2D albedo;
layout(set = 2, binding = 2) uniform sampler2D metallicRoughnessMap;
layout(set = 2, binding = 3) uniform sampler2D normalMap;
layout(set = 2, binding = 4) uniform sampler2D occlusionMap;
layout(set = 2, binding = 5) uniform sampler2D emissiveMap;

#define MGE_LOCAL_LIGHTS
#define MGE_SHADOWS
#define MGE_ENVIRONMENT
#include "mge/lighting.glsl"
#include "mge/decals.glsl"

// MeshMaterial (#363). MGE_MATERIAL_TABLE: from the vertex shader, which reads it from a table (#521)
#ifdef MGE_MATERIAL_TABLE
layout(location = 6) flat in vec4 materialPbr;
layout(location = 7) flat in vec4 materialEmissive;
#else
layout(set = 3, binding = 3) uniform Material {
    vec4 materialPbr;      // x: metallic, y: roughness, z: normal scale, w: occlusion strength
    vec4 materialEmissive; // rgb: emissive factor, w: flags (1 PBR, 2 normal map, 4 occlusion map, 8 without decals)
};
#endif

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec3 inWorldPosition;
layout(location = 3) in vec3 inWorldNormal;
layout(location = 4) flat in vec2 inDetail; // x: scale, y: procedural detail intensity
layout(location = 5) flat in vec4 inFlash;  // rgb: colour, a: amount (MeshMaterial::flash)
layout(location = 0) out vec4 outColor;

// 3D value noise (integer hash + smooth interpolation), in [0, 1]
float hash(vec3 p) {
    p = fract(p * 0.3183099 + 0.1);
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}
float valueNoise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash(i + vec3(0, 0, 1)), hash(i + vec3(1, 0, 1)), f.x), mix(hash(i + vec3(0, 1, 1)), hash(i + vec3(1, 1, 1)), f.x), f.y),
               f.z);
}

// Tangent-space normal map applied with a per-pixel cotangent frame built from screen-space derivatives
// (no vertex tangents needed; ADR 0013)
vec3 applyNormalMap(vec3 n, vec3 worldPosition, vec2 uv) {
    vec3 dp1 = dFdx(worldPosition);
    vec3 dp2 = dFdy(worldPosition);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, n);
    vec3 dp1perp = cross(n, dp1);
    vec3 t = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 b = dp2perp * duv1.y + dp1perp * duv2.y;
    float scale = max(dot(t, t), dot(b, b));
    if (scale < 1e-20) return n; // No UV gradient (untextured or degenerate)
    float invmax = inversesqrt(scale);
    vec3 m = texture(normalMap, uv).xyz * 2.0 - 1.0;
    m.xy *= materialPbr.z;
    return normalize(mat3(t * invmax, b * invmax, n) * m);
}

void main() {
    vec4 base = texture(albedo, inUv) * inColor;
#ifdef MGE_CUTOUT
    if (base.a < 0.5) discard; // Cutout: leaves, plants (writes depth, no sorting needed)
    base.a = 1.0;
#endif

    // Procedural detail (#34): world-space brightness variation for untextured meshes. Sampled
    // slightly inward from the face so each block gets a stable pattern
    if (inDetail.y > 0.0) {
        vec3 p = (inWorldPosition - normalize(inWorldNormal) * 0.01) * inDetail.x;
        float detail = valueNoise(p) * 0.6 + valueNoise(p * 2.7) * 0.4;
        base.rgb *= 1.0 + (detail - 0.5) * 2.0 * inDetail.y;
    }

    int flags = int(materialEmissive.w + 0.5);
    vec3 n = normalize(inWorldNormal);
    if (!gl_FrontFacing) n = -n; // Double-sided materials light back faces from behind
    vec3 faceNormal = n;
    if ((flags & 2) != 0) n = applyNormalMap(n, inWorldPosition, inUv);
    float occlusion = 1.0;
    if ((flags & 4) != 0) occlusion = mix(1.0, texture(occlusionMap, inUv).r, materialPbr.w);
    float metallic = 0.0;
    float roughness = 1.0;
    if ((flags & 1) != 0) {
        vec4 mr = texture(metallicRoughnessMap, inUv);
        metallic = clamp(materialPbr.x * mr.b, 0.0, 1.0);
        roughness = clamp(materialPbr.y * mr.g, 0.0, 1.0);
    }
    vec3 glow = vec3(0.0);
    if ((flags & 8) == 0) applyDecals(inWorldPosition, faceNormal, base.rgb, n, metallic, roughness, glow);

    vec3 lit;
    if ((flags & 1) != 0) {
        PbrSurface surface;
        surface.albedo = base.rgb;
        surface.normal = n;
        surface.metallic = metallic;
        surface.roughness = roughness;
        surface.occlusion = occlusion;
        lit = calculatePbrLighting(surface, inWorldPosition);
    } else {
        lit = calculateLighting(base.rgb, n, inWorldPosition, occlusion);
    }
    lit += materialEmissive.rgb * texture(emissiveMap, inUv).rgb + glow;
    lit = applyFog(lit, inWorldPosition);
    outColor = vec4(mix(lit, inFlash.rgb, clamp(inFlash.a, 0.0, 1.0)), base.a);
}

#endif // MGE_MESH_SHADING_GLSL
