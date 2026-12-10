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

#ifdef MGE_SHADOWS
// Sun shadows (#211): cascaded shadow map (depth array, compare sampler) at fragment set 2 binding 1, and the
// cascades at set 3 binding 2. count = 0: no shadows (MeshRenderer binds a dummy map).
layout(set = 2, binding = 1) uniform sampler2DArrayShadow shadowMap;
layout(set = 3, binding = 2) uniform Shadows {
    mat4 shadowViewProjection[4];
    vec4 shadowSplits;    // View depth where each cascade ends
    vec4 shadowTexel;     // World size of one texel per cascade
    vec4 shadowParams;    // x: cascade count, y: depth bias, z: normal offset (texels), w: max distance
    vec4 shadowCamera;    // xyz: camera forward (for the view depth), w: 1 / resolution
    mat4 spotShadowViewProjection; // Shadowed spot light (#212)
    vec4 spotShadowParams;         // x: layer (< 0: none), y: depth bias, z: normal offset (world units)
};

float sampleCascade(int c, vec3 worldPosition, vec3 n) {
    vec3 offsetPosition = worldPosition + n * (shadowParams.z * shadowTexel[c]);
    vec4 p = shadowViewProjection[c] * vec4(offsetPosition, 1.0);
    p.xyz /= p.w;
    vec2 uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); // Y-up NDC, texture rows from the top
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) || p.z > 1.0) return 1.0;
    float depth = p.z - shadowParams.y;
    // 3×3 PCF
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += texture(shadowMap, vec4(uv + vec2(x, y) * shadowCamera.w, float(c), depth));
    return lit / 9.0;
}

// Shadowed spot light (#212): 1 = lit, 0 = in its shadow. Perspective depth in the spot layer, 3×3 PCF
float calculateSpotShadow(vec3 worldPosition, vec3 n) {
    if (spotShadowParams.x < 0.0) return 1.0;
    vec4 p = spotShadowViewProjection * vec4(worldPosition + n * spotShadowParams.z, 1.0);
    if (p.w <= 0.0) return 1.0;
    p.xyz /= p.w;
    vec2 uv = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) || p.z > 1.0) return 1.0;
    float depth = p.z - spotShadowParams.y;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += texture(shadowMap, vec4(uv + vec2(x, y) * shadowCamera.w, spotShadowParams.x, depth));
    return lit / 9.0;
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
// Local point/spot lights (#212): up to 8 per draw, chosen on the CPU (MeshRenderer::setLocalLights).
// Fragment: set 3, binding 1.
#define MGE_MAX_LOCAL_LIGHTS 8u
layout(set = 3, binding = 1) uniform LocalLights {
    uvec4 localLightCount;                      // x: lights in use, y: shadowed spot light index + 1 (0: none)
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
        float shadow = 1.0;
#ifdef MGE_SHADOWS
        if (localLightCount.y == i + 1u) shadow = calculateSpotShadow(worldPosition, n);
#endif
        sum += localColor[i].rgb * (x * x) * cone * shadow * max(dot(n, l), 0.0);
    }
    return sum;
}
#endif

// Computes hemispheric ambient + diffuse sunlight (Lambert) [+ local lights]
vec3 calculateLighting(vec3 albedo, vec3 normal, vec3 worldPosition) {
    vec3 n = normalize(normal);
    vec3 ambient = mix(groundAmbient.rgb, skyAmbient.rgb, n.y * 0.5 + 0.5);
    float sunAmount = max(dot(n, toSun.xyz), 0.0);
#ifdef MGE_SHADOWS
    if (sunAmount > 0.0) sunAmount *= calculateShadow(worldPosition, n);
#endif
    vec3 light = ambient + sunColor.rgb * sunAmount;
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
