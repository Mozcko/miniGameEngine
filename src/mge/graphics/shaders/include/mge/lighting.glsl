// Directional lighting (sun), hemispheric ambient, and linear distance fog.
// Used by mesh.frag and mesh_cutout.frag.
#ifndef MGE_LIGHTING_GLSL
#define MGE_LIGHTING_GLSL

// Fragment: set 3, binding 0. All vec4 to avoid relying on std140 alignment rules.
layout(set = 3, binding = 0) uniform Lighting {
    vec4 toSun;          // xyz: direction toward the sun (normalized)
    vec4 sunColor;       // rgb
    vec4 skyAmbient;     // rgb: ambient for upward-facing normals
    vec4 groundAmbient;  // rgb: ambient for downward-facing normals
    vec4 fogColor;       // rgb
    vec4 fogParams;      // x: start, y: end, z: 1 = fog enabled
    vec4 cameraPosition; // xyz
};

#ifdef MGE_LOCAL_LIGHTS
// Local point/spot lights (#212): up to 8 per draw, chosen on the CPU (MeshRenderer::setLocalLights).
// Fragment: set 3, binding 1.
#define MGE_MAX_LOCAL_LIGHTS 8u
layout(set = 3, binding = 1) uniform LocalLights {
    uvec4 localLightCount;                      // x: lights in use
    vec4 localPositionRange[MGE_MAX_LOCAL_LIGHTS]; // xyz: position, w: range
    vec4 localColor[MGE_MAX_LOCAL_LIGHTS];         // rgb: color × intensity, w: cos(inner angle)
    vec4 localDirection[MGE_MAX_LOCAL_LIGHTS];     // xyz: spot direction, w: cos(outer angle), ≤ -1 = point light
};

// Lambert from each local light with a smooth range falloff (1 − (d/range)²)² and a soft spot cone
vec3 calculateLocalLights(vec3 n, vec3 worldPosition) {
    vec3 sum = vec3(0.0);
    for (uint i = 0u; i < min(localLightCount.x, MGE_MAX_LOCAL_LIGHTS); ++i) {
        vec3 toLight = localPositionRange[i].xyz - worldPosition;
        float d = length(toLight);
        float range = localPositionRange[i].w;
        float x = clamp(1.0 - (d * d) / (range * range), 0.0, 1.0);
        vec3 l = toLight / max(d, 1e-4);
        float cone = 1.0;
        if (localDirection[i].w > -1.0)
            cone = smoothstep(localDirection[i].w, localColor[i].w, dot(-l, localDirection[i].xyz));
        sum += localColor[i].rgb * (x * x) * cone * max(dot(n, l), 0.0);
    }
    return sum;
}
#endif

// Computes hemispheric ambient + diffuse sunlight (Lambert) [+ local lights]
vec3 calculateLighting(vec3 albedo, vec3 normal, vec3 worldPosition) {
    vec3 n = normalize(normal);
    vec3 ambient = mix(groundAmbient.rgb, skyAmbient.rgb, n.y * 0.5 + 0.5);
    vec3 light = ambient + sunColor.rgb * max(dot(n, toSun.xyz), 0.0);
#ifdef MGE_LOCAL_LIGHTS
    light += calculateLocalLights(n, worldPosition);
#endif
    return albedo * light;
}

vec3 calculateLighting(vec3 albedo, vec3 normal) {
    return calculateLighting(albedo, normal, vec3(0.0));
}

// Fog factor in [0, 1] based on distance to camera
float calculateFogFactor(vec3 worldPosition) {
    float distanceToCamera = length(worldPosition - cameraPosition.xyz);
    return fogParams.z * clamp((distanceToCamera - fogParams.x) / max(fogParams.y - fogParams.x, 0.001), 0.0, 1.0);
}

// Applies fog by blending toward fogColor based on distance
vec3 applyFog(vec3 litColor, vec3 worldPosition) {
    float fog = calculateFogFactor(worldPosition);
    return mix(litColor, fogColor.rgb, fog);
}

// Applies full lighting and fog
vec3 applyLightingAndFog(vec3 albedo, vec3 normal, vec3 worldPosition) {
    vec3 lit = calculateLighting(albedo, normal, worldPosition);
    return applyFog(lit, worldPosition);
}

#endif // MGE_LIGHTING_GLSL
