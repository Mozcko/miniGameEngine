// Directional lighting (sun), hemispheric ambient, linear distance fog, volumetric fog (#527) and PBR shading (#363).
// Used by mesh_shading.glsl (mesh.frag, mesh_cutout.frag) and sdf_pass.glsl.
#ifndef MGE_LIGHTING_GLSL
#define MGE_LIGHTING_GLSL

// Compute shaders (fog_scatter.comp) have their uniforms and resources elsewhere
#ifndef MGE_LIGHTING_UNIFORMS
#define MGE_LIGHTING_UNIFORMS 3 // Sets
#define MGE_LIGHTING_RESOURCES 2
#define MGE_SHADOW_MAP_BINDING 1
#define MGE_LOCAL_LIGHTS_BINDING 15 // Then the clusters
#endif
#ifndef MGE_SHADOW_RADIUS
#define MGE_SHADOW_RADIUS 1 // PCF over (2 × radius + 1)² texels
#endif

#ifdef MGE_REFLECTIONS
#define MGE_MAX_PROBES 16
struct ReflectionProbe {
    vec4 toBox[3];  // Rows: world to the box, [-1, 1] on each axis
    vec4 halfSize;  // Metres; w: over how many of them it fades outside
    vec4 position;  // Where it was taken; w: layer
    vec4 options;   // x: intensity, y: how much of the ambient light it replaces, z: 1 = box projection
};
#endif

// Fragment: set 3, binding 0. All vec4 to avoid relying on std140 alignment rules.
layout(set = MGE_LIGHTING_UNIFORMS, binding = 0) uniform Lighting {
    vec4 toSun;          // xyz: direction toward the sun (normalized)
    vec4 sunColor;       // rgb
    vec4 skyAmbient;     // rgb: ambient for upward-facing normals
    vec4 groundAmbient;  // rgb: ambient for downward-facing normals
    vec4 fogColor;       // rgb
    vec4 fogParams;      // x: start, y: end, z: 1 = fog enabled
    vec4 cameraPosition; // xyz
#ifdef MGE_ENVIRONMENT
    vec4 environmentParams; // Image-based lighting (#364): x intensity (0 = off), y last specular mip (roughness 1)
#endif
#ifdef MGE_REFLECTIONS
    // The image of the scene that reflections look into (mge/reflections.glsl, #526)
    mat4 sceneToClip;   // World to clip space of its camera
    mat4 sceneFromClip;
    vec4 sceneToUv;     // xy: scale, zw: offset, from NDC
    vec4 sceneUvLimits; // xy: least, zw: greatest
    vec4 sceneTrace;    // x: reach (0 = off), y: thickness, z: steps, w: greatest roughness
    vec4 sceneTrace2;   // x: intensity, y: last mip, z: pixels per metre at a depth of 1, w: 1 = there is an image
    vec4 probeParams;   // x: count, y: last specular mip, z: mip with the irradiance
    ReflectionProbe probes[MGE_MAX_PROBES]; // The smallest first
#endif
#ifdef MGE_FOG_VOLUME_BINDING
    // Volumetric fog (mge/fog.glsl, #527)
    mat4 fogVolumeClip;   // World to clip space
    vec4 fogVolumeDepth;  // dot(it, (world, 1)) = depth
    vec4 fogVolumeSlices; // x: slices (0 = off), y: 1 / distance
#endif
};

#ifdef MGE_FOG_VOLUME_BINDING
#include "mge/fog.glsl"
#endif

#ifdef MGE_SHADOWS
// Sun shadows (#211): cascaded shadow map (depth array, compare sampler) at fragment set 2 binding 1, and the
// cascades at set 3 binding 2. count = 0: no shadows (MeshRenderer binds a dummy map).
layout(set = MGE_LIGHTING_RESOURCES, binding = MGE_SHADOW_MAP_BINDING) uniform sampler2DArrayShadow shadowMap;
layout(set = MGE_LIGHTING_UNIFORMS, binding = 2) uniform Shadows {
    mat4 shadowViewProjection[4];
    vec4 shadowSplits;    // View depth where each cascade ends
    vec4 shadowTexel;     // World size of one texel per cascade
    vec4 shadowParams;    // x: cascade count, y: depth bias, z: normal offset (texels), w: max distance
    vec4 shadowCamera;    // xyz: camera forward (for the view depth), w: 1 / resolution
    // Local-light shadow atlas (#365): per slot (a spot's tile, or one cube face of a point light)
    mat4 shadowSlotViewProjection[16];
    vec4 shadowSlotRect[16];  // xy: tile offset, zw: tile size (texture coordinates)
    vec4 localShadowParams;   // x: atlas layer (< 0: none), y: depth bias, z: normal offset (world units)
};

float sampleCascade(int c, vec3 worldPosition, vec3 n) {
    vec3 offsetPosition = worldPosition + n * (shadowParams.z * shadowTexel[c]);
    vec4 p = shadowViewProjection[c] * vec4(offsetPosition, 1.0);
    p.xyz /= p.w;
    vec2 uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); // Y-up NDC, texture rows from the top
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) || p.z > 1.0) return 1.0;
    float depth = p.z - shadowParams.y;
    // PCF
    float lit = 0.0;
    for (int y = -MGE_SHADOW_RADIUS; y <= MGE_SHADOW_RADIUS; ++y)
        for (int x = -MGE_SHADOW_RADIUS; x <= MGE_SHADOW_RADIUS; ++x)
            lit += texture(shadowMap, vec4(uv + vec2(x, y) * shadowCamera.w, float(c), depth));
    return lit / float((2 * MGE_SHADOW_RADIUS + 1) * (2 * MGE_SHADOW_RADIUS + 1));
}

// Local-light shadow (#365) from atlas slot `slot`: 1 = lit, 0 = in shadow. Perspective depth, 3×3 PCF kept
// inside the slot's tile
float sampleShadowSlot(int slot, vec3 worldPosition, vec3 n) {
    if (localShadowParams.x < 0.0) return 1.0;
    vec4 p = shadowSlotViewProjection[slot] * vec4(worldPosition + n * localShadowParams.z, 1.0);
    if (p.w <= 0.0) return 1.0;
    p.xyz /= p.w;
    vec2 uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) || p.z > 1.0) return 1.0;
    vec4 rect = shadowSlotRect[slot];
    float texel = shadowCamera.w;
    vec2 lo = rect.xy + vec2(texel * 0.5);
    vec2 hi = rect.xy + rect.zw - vec2(texel * 0.5);
    vec2 atlasUv = rect.xy + uv * rect.zw;
    float depth = p.z - localShadowParams.y;
    float lit = 0.0;
    for (int y = -MGE_SHADOW_RADIUS; y <= MGE_SHADOW_RADIUS; ++y)
        for (int x = -MGE_SHADOW_RADIUS; x <= MGE_SHADOW_RADIUS; ++x)
            lit += texture(shadowMap, vec4(clamp(atlasUv + vec2(x, y) * texel, lo, hi), localShadowParams.x, depth));
    return lit / float((2 * MGE_SHADOW_RADIUS + 1) * (2 * MGE_SHADOW_RADIUS + 1));
}

// 1 = fully lit by the sun, 0 = in shadow
float calculateShadow(vec3 worldPosition, vec3 n) {
    int count = int(shadowParams.x);
    if (count <= 0) return 1.0;
    float viewDepth = dot(worldPosition - cameraPosition.xyz, shadowCamera.xyz);
    if (viewDepth > shadowParams.w) return 1.0;
    int c = 0;
    while (c < count - 1 && viewDepth > shadowSplits[c]) c++;
    float shadow = sampleCascade(c, worldPosition, n);
    // Fade out over the last 10 % of the distance
    float fade = clamp((shadowParams.w - viewDepth) / (0.1 * shadowParams.w), 0.0, 1.0);
    return mix(1.0, shadow, fade);
}
#endif

#ifdef MGE_LOCAL_LIGHTS
// Local point/spot lights (#212, #520): the view is cut into clusters, each with the list of lights that may
// reach it (LightClusters fills them before the pass), so the number of lights in the scene doesn't matter.
// Fragment: set 3, binding 1, and storage buffers after the samplers of mesh_shading.glsl.
#include "mge/light_clusters.glsl"
layout(set = MGE_LIGHTING_UNIFORMS, binding = 1) uniform LocalLights {
    mat4 localLightClip;    // World to clip space
    vec4 localLightDepth;   // dot(it, (world, 1)) = depth
    vec4 localLightSlices;  // x: where the lights begin, y: end (nothing is lit outside), slice = z × f(depth) + w
    vec4 localLightOptions; // x: 1 = perspective: f = log2, else f(depth) = depth
    vec4 decalSlices;       // As localLightSlices, for the clusters of the decals (mge/decals.glsl)
};
layout(std430, set = MGE_LIGHTING_RESOURCES, binding = MGE_LOCAL_LIGHTS_BINDING) readonly buffer LocalLightList {
    ClusteredLight localLights[];
};
layout(std430, set = MGE_LIGHTING_RESOURCES, binding = MGE_LOCAL_LIGHTS_BINDING + 1) readonly buffer LocalLightClusters {
    uint localLightClusters[];
};

// Where the words of the cluster around a point begin. False: it is in none
bool clusterAround(vec3 worldPosition, vec4 slices, out uint first) {
    first = 0u;
    vec4 p = vec4(worldPosition, 1.0);
    float depth = dot(localLightDepth, p);
    if (!(depth >= slices.x && depth <= slices.y)) return false;
    vec4 clip = localLightClip * p;
    vec2 tile = (clip.xy / clip.w * 0.5 + 0.5) * vec2(MGE_LIGHT_GRID.xy);
    float slice = (localLightOptions.x > 0.5 ? log2(max(depth, 1e-20)) : depth) * slices.z + slices.w;
    uvec3 cell = uvec3(clamp(vec3(tile, slice), vec3(0.0), vec3(MGE_LIGHT_GRID) - 0.5));
    first = (cell.x + MGE_LIGHT_GRID.x * (cell.y + MGE_LIGHT_GRID.y * cell.z)) * MGE_LIGHT_CLUSTER_WORDS;
    return true;
}

// Where the list of lights that may reach a point begins, and how many are on it
uint localLightsAround(vec3 worldPosition, out uint count) {
    count = 0u;
    uint list;
    if (!clusterAround(worldPosition, localLightSlices, list)) return 0u;
    count = min(localLightClusters[list], MGE_MAX_CLUSTER_LIGHTS);
    return list + 1u;
}

// Index into localLights of light i of a list
uint localLightAt(uint list, uint i) {
    uint pair = localLightClusters[list + i / 2u];
    return (i & 1u) == 0u ? pair & 0xffffu : pair >> 16u;
}

// Light reaching worldPosition from local light i (colour × range falloff × spot cone × shadow), and the
// direction toward it in l. Falloff (1 − (d/range)²)², soft spot cone
vec3 localLightRadiance(uint i, vec3 worldPosition, vec3 n, out vec3 l) {
    vec3 toLight = localLights[i].positionRange.xyz - worldPosition;
    float d = length(toLight);
    float range = localLights[i].positionRange.w;
    float x = clamp(1.0 - (d * d) / (range * range), 0.0, 1.0);
    l = toLight / max(d, 1e-4);
    float cone = 1.0;
    if (localLights[i].direction.w > -1.0)
        cone = smoothstep(localLights[i].direction.w, localLights[i].color.w, dot(-l, localLights[i].direction.xyz));
    float shadow = 1.0;
#ifdef MGE_SHADOWS
    int slot = int(localLights[i].shadow.x);
    if (slot >= 0) {
        if (localLights[i].shadow.y > 1.5) { // Point light: the cube face along the major axis of light → point
            vec3 d = -toLight;
            vec3 a = abs(d);
            if (a.x >= a.y && a.x >= a.z) slot += d.x > 0.0 ? 0 : 1;
            else if (a.y >= a.z) slot += d.y > 0.0 ? 2 : 3;
            else slot += d.z > 0.0 ? 4 : 5;
        }
        shadow = sampleShadowSlot(slot, worldPosition, n);
    }
#endif
    return localLights[i].color.rgb * (x * x) * cone * shadow;
}

// Lambert from each local light
vec3 calculateLocalLights(vec3 n, vec3 worldPosition) {
    vec3 sum = vec3(0.0);
    uint count;
    uint list = localLightsAround(worldPosition, count);
    for (uint i = 0u; i < count; ++i) {
        vec3 l;
        vec3 radiance = localLightRadiance(localLightAt(list, i), worldPosition, n, l);
        sum += radiance * max(dot(n, l), 0.0);
    }
    return sum;
}
#endif

// Hemisphere ambient for a direction (sky above, ground below)
vec3 hemisphereAmbient(vec3 direction) {
    return mix(groundAmbient.rgb, skyAmbient.rgb, direction.y * 0.5 + 0.5);
}

#ifdef MGE_ENVIRONMENT
// Image-based lighting (#364): EnvironmentMap cubemaps at fragment set 2 bindings 6-8, parameters at the end of
// the Lighting block. Intensity 0: no environment (MeshRenderer binds stand-ins), the hemisphere is used instead.
layout(set = 2, binding = 6) uniform samplerCube environmentIrradiance;
layout(set = 2, binding = 7) uniform samplerCube environmentSpecular;
layout(set = 2, binding = 8) uniform sampler2D environmentBrdfLut;
#endif

#ifdef MGE_REFLECTIONS
#include "mge/reflections.glsl"
#endif

// Diffuse ambient light arriving around normal n: the environment's irradiance, or the hemisphere, and the
// reflection probes that replace it (#526)
vec3 diffuseAmbient(vec3 n, vec3 worldPosition) {
    vec3 light;
#ifdef MGE_ENVIRONMENT
    if (environmentParams.x > 0.0) light = textureLod(environmentIrradiance, n, 0.0).rgb * environmentParams.x;
    else
#endif
        light = hemisphereAmbient(n);
#ifdef MGE_REFLECTIONS
    if (probeParams.x > 0.0) light = addProbes(light, worldPosition, n, probeParams.z, true);
#endif
    return light;
}

// Light arriving along r at a surface of that roughness, seen from v: what it reflects, before Fresnel.
// inView: how much of the reflections of what is in view to use, 0 to 1
vec3 specularAmbient(vec3 n, vec3 v, vec3 worldPosition, float roughness, float inView) {
    vec3 r = reflect(-v, n);
    vec3 light;
#ifdef MGE_ENVIRONMENT
    if (environmentParams.x > 0.0)
        light = textureLod(environmentSpecular, r, roughness * environmentParams.y).rgb * environmentParams.x;
    else
#endif
        light = hemisphereAmbient(normalize(mix(r, n, roughness * roughness)));
#ifdef MGE_REFLECTIONS
    if (probeParams.x > 0.0) light = addProbes(light, worldPosition, r, roughness * probeParams.y, false);
    vec4 seen = traceScene(worldPosition, r, v, roughness);
    light = mix(light, seen.rgb, seen.a * inView);
#endif
    return light;
}

// Fraction of sunlight reaching worldPosition (1 = lit, 0 = in shadow)
float sunVisibility(vec3 worldPosition, vec3 n) {
#ifdef MGE_SHADOWS
    return calculateShadow(worldPosition, n);
#else
    return 1.0;
#endif
}

// Computes hemispheric ambient (× occlusion) + diffuse sunlight (Lambert) [+ local lights]
vec3 calculateLighting(vec3 albedo, vec3 normal, vec3 worldPosition, float occlusion) {
    vec3 n = normalize(normal);
    vec3 ambient = diffuseAmbient(n, worldPosition) * occlusion;
    float sunAmount = max(dot(n, toSun.xyz), 0.0);
    if (sunAmount > 0.0) sunAmount *= sunVisibility(worldPosition, n);
    vec3 light = ambient + sunColor.rgb * sunAmount;
#ifdef MGE_LOCAL_LIGHTS
    light += calculateLocalLights(n, worldPosition);
#endif
    return albedo * light;
}

vec3 calculateLighting(vec3 albedo, vec3 normal, vec3 worldPosition) {
    return calculateLighting(albedo, normal, worldPosition, 1.0);
}

vec3 calculateLighting(vec3 albedo, vec3 normal) {
    return calculateLighting(albedo, normal, vec3(0.0), 1.0);
}

// --- PBR (#363): glTF metallic-roughness, Cook-Torrance with GGX, height-correlated Smith and Schlick ---
// Light colours keep the Lambert convention (a white dielectric lit by colour c at normal incidence
// reflects about c), so the same Lighting works for both shading models.
#define MGE_PI 3.14159265359

struct PbrSurface {
    vec3 albedo;     // Base colour
    vec3 normal;     // Normalized, world space
    float metallic;  // [0, 1]
    float roughness; // Perceptual roughness [0, 1]
    float occlusion; // Ambient occlusion [0, 1]
};

float distributionGgx(float nh, float a) {
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (MGE_PI * d * d);
}

// Height-correlated Smith visibility, V = G / (4 (n·l)(n·v))
float visibilitySmithGgx(float nl, float nv, float a) {
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-5);
}

vec3 fresnelSchlick(float cosTheta, vec3 f0) {
    return f0 + (1.0 - f0) * pow(1.0 - cosTheta, 5.0);
}

// Diffuse + specular reflected toward v from a light of `radiance` in direction l
vec3 pbrDirect(PbrSurface s, vec3 v, vec3 l, vec3 radiance) {
    float nl = dot(s.normal, l);
    if (nl <= 0.0) return vec3(0.0);
    vec3 h = normalize(v + l);
    float nv = max(dot(s.normal, v), 1e-4);
    float nh = max(dot(s.normal, h), 0.0);
    float a = max(s.roughness * s.roughness, 0.002);
    vec3 f0 = mix(vec3(0.04), s.albedo, s.metallic);
    vec3 f = fresnelSchlick(max(dot(v, h), 0.0), f0);
    vec3 specular = f * (distributionGgx(nh, a) * visibilitySmithGgx(nl, nv, a));
    vec3 diffuse = (1.0 - f) * (1.0 - s.metallic) * s.albedo / MGE_PI;
    return (diffuse + specular) * radiance * (nl * MGE_PI);
}

// Split-sum environment BRDF, analytic fit (Karis, "Physically Based Shading on Mobile")
vec3 environmentBrdf(vec3 f0, float roughness, float nv) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}

// Ambient light: diffuse, and what the surface reflects (specularAmbient), weighted with the split-sum BRDF: from
// the lookup table of the environment (#364), or else an analytic one
vec3 pbrAmbient(PbrSurface s, vec3 v, vec3 worldPosition) {
    float nv = max(dot(s.normal, v), 1e-4);
    vec3 f0 = mix(vec3(0.04), s.albedo, s.metallic);
    vec3 specularWeight;
#ifdef MGE_ENVIRONMENT
    if (environmentParams.x > 0.0) {
        vec2 ab = textureLod(environmentBrdfLut, vec2(nv, s.roughness), 0.0).rg;
        specularWeight = f0 * ab.x + ab.y;
    } else
#endif
        specularWeight = environmentBrdf(f0, s.roughness, nv);
    vec3 diffuse = (1.0 - specularWeight) * (1.0 - s.metallic) * s.albedo * diffuseAmbient(s.normal, worldPosition);
    return (diffuse + specularWeight * specularAmbient(s.normal, v, worldPosition, s.roughness, 1.0)) * s.occlusion;
}

// Sun (shadowed) + hemisphere ambient [+ local lights] for a PBR surface seen from the camera
vec3 calculatePbrLighting(PbrSurface s, vec3 worldPosition) {
    vec3 v = normalize(cameraPosition.xyz - worldPosition);
    vec3 color = pbrAmbient(s, v, worldPosition);
    if (dot(s.normal, toSun.xyz) > 0.0)
        color += pbrDirect(s, v, toSun.xyz, sunColor.rgb * sunVisibility(worldPosition, s.normal));
#ifdef MGE_LOCAL_LIGHTS
    uint count;
    uint list = localLightsAround(worldPosition, count);
    for (uint i = 0u; i < count; ++i) {
        vec3 l;
        vec3 radiance = localLightRadiance(localLightAt(list, i), worldPosition, s.normal, l);
        color += pbrDirect(s, v, l, radiance);
    }
#endif
    return color;
}

// Fog factor in [0, 1] based on distance to camera
float calculateFogFactor(vec3 worldPosition) {
    float distanceToCamera = length(worldPosition - cameraPosition.xyz);
    return fogParams.z * clamp((distanceToCamera - fogParams.x) / max(fogParams.y - fogParams.x, 0.001), 0.0, 1.0);
}

// Applies fog by blending toward fogColor based on distance, then the volumetric fog
vec3 applyFog(vec3 litColor, vec3 worldPosition) {
    float fog = calculateFogFactor(worldPosition);
    vec3 color = mix(litColor, fogColor.rgb, fog);
#ifdef MGE_FOG_VOLUME_BINDING
    vec4 volume = volumetricFog(worldPosition);
    color = color * volume.a + volume.rgb;
#endif
    return color;
}

// Applies full lighting and fog
vec3 applyLightingAndFog(vec3 albedo, vec3 normal, vec3 worldPosition) {
    vec3 lit = calculateLighting(albedo, normal, worldPosition);
    return applyFog(lit, worldPosition);
}

#endif // MGE_LIGHTING_GLSL
