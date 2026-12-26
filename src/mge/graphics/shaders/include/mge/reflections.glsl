// Light that a surface reflects from its surroundings (#526): the environment (#364) or the hemisphere, over it
// the reflection probes around the surface, and over these what the camera sees where the reflected ray hits it
// (screen-space reflections). Included by lighting.glsl with MGE_REFLECTIONS; MeshRenderer fills all of it.
#ifndef MGE_REFLECTIONS_GLSL
#define MGE_REFLECTIONS_GLSL

// One layer of six faces per probe. The mips are as in environmentSpecular, and one more has the irradiance
layout(set = 2, binding = 11) uniform samplerCubeArray probeMaps;
// The image of the scene to look into (SceneCopy), and its depth buffer
layout(set = 2, binding = 12) uniform sampler2D sceneColor;
layout(set = 2, binding = 13) uniform sampler2D sceneDepth;

// As reflectionProbeWeight and reflectionProbeLookup in ReflectionProbe.cpp
float probeWeight(int i, vec3 worldPosition) {
    vec4 p = vec4(worldPosition, 1.0);
    vec3 local = abs(vec3(dot(probes[i].toBox[0], p), dot(probes[i].toBox[1], p), dot(probes[i].toBox[2], p)));
    vec3 outside = max(local - 1.0, vec3(0.0)) * probes[i].halfSize.xyz;
    float distanceOutside = max(max(outside.x, outside.y), outside.z);
    return clamp(1.0 - distanceOutside / probes[i].halfSize.w, 0.0, 1.0);
}

vec3 probeLookup(int i, vec3 worldPosition, vec3 direction) {
    if (probes[i].options.z < 0.5) return direction;
    vec4 p = vec4(worldPosition, 1.0);
    vec4 d = vec4(direction, 0.0);
    vec3 from = vec3(dot(probes[i].toBox[0], p), dot(probes[i].toBox[1], p), dot(probes[i].toBox[2], p));
    vec3 along = vec3(dot(probes[i].toBox[0], d), dot(probes[i].toBox[1], d), dot(probes[i].toBox[2], d));
    vec3 side = mix(vec3(-1.0), vec3(1.0), greaterThan(along, vec3(0.0)));
    vec3 t = mix(vec3(1e9), (side - from) / along, greaterThan(abs(along), vec3(1e-6)));
    return worldPosition + direction * max(min(min(t.x, t.y), t.z), 0.0) - probes[i].position.xyz;
}

// The probes over `light`. mip: of their maps. diffuse: only as much as each replaces the ambient light
vec3 addProbes(vec3 light, vec3 worldPosition, vec3 direction, float mip, bool diffuse) {
    float left = 1.0;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < int(probeParams.x) && left > 0.005; ++i) {
        float weight = probeWeight(i, worldPosition) * left;
        if (diffuse) weight *= probes[i].options.y;
        if (weight <= 0.0) continue;
        vec3 lookup = diffuse ? direction : probeLookup(i, worldPosition, direction);
        sum += textureLod(probeMaps, vec4(lookup, probes[i].position.w), mip).rgb * (weight * probes[i].options.x);
        left -= weight;
    }
    return sum + light * left;
}

// --- The image of the scene ---

vec2 sceneUv(vec2 ndc) { return clamp(ndc * sceneToUv.xy + sceneToUv.zw, sceneUvLimits.xy, sceneUvLimits.zw); }

// Of a pixel of it, as the depth buffer has it
float sceneDeviceDepth(vec2 ndc) { return textureLod(sceneDepth, sceneUv(ndc), 0.0).r; }

// From the camera along its view (perspective cameras)
float sceneViewDepth(vec2 ndc, float deviceDepth) {
    return 1.0 / dot(vec4(sceneFromClip[0][3], sceneFromClip[1][3], sceneFromClip[2][3], sceneFromClip[3][3]),
                     vec4(ndc, deviceDepth, 1.0));
}

vec3 scenePosition(vec2 ndc, float deviceDepth) {
    vec4 p = sceneFromClip * vec4(ndc, deviceDepth, 1.0);
    return p.xyz / p.w;
}

// What a ray from a surface hits in the image; a: how much to trust it, 0 = nothing. v: toward the camera
vec4 traceScene(vec3 origin, vec3 direction, vec3 v, float roughness) {
    float reach = sceneTrace.x;
    float trust = sceneTrace2.x * (1.0 - smoothstep(0.7 * sceneTrace.w, sceneTrace.w, roughness));
    // Of what looks away from the camera the image only has the other side
    trust *= 1.0 - smoothstep(0.35, 0.8, dot(direction, v));
    if (reach <= 0.0 || trust <= 0.0) return vec4(0.0);

    vec4 a = sceneToClip * vec4(origin, 1.0);
    vec4 b = sceneToClip * vec4(origin + direction * reach, 1.0);
    if (a.w <= 0.0) return vec4(0.0);
    float nearest = min(a.w, 0.05);
    if (b.w < nearest) b = mix(a, b, (a.w - nearest) / (a.w - b.w)); // Only as far as in front of the camera
    // Straight in the image, where 1 / depth is linear
    vec3 from = vec3(a.xy, 1.0) / a.w;
    vec3 across = vec3(b.xy, 1.0) / b.w - from;
    if (any(greaterThan(abs(from.xy), vec2(1.0)))) return vec4(0.0);
    vec2 leaves = mix(vec2(1e9), (sign(across.xy) - from.xy) / across.xy, greaterThan(abs(across.xy), vec2(1e-6)));
    across *= min(min(leaves.x, leaves.y), 1.0);

    int steps = int(sceneTrace.z);
    float last = 0.0;
    float lastDepth = a.w;
    for (int i = 1; i <= steps; ++i) {
        float t = float(i) / float(steps);
        vec3 p = from + across * t;
        float rayDepth = 1.0 / p.z;
        float behind = rayDepth - sceneViewDepth(p.xy, sceneDeviceDepth(p.xy));
        if (behind > 0.003 * rayDepth && behind < sceneTrace.y + abs(rayDepth - lastDepth)) {
            // Somewhere since the last step it went in
            float lo = last;
            float hi = t;
            for (int k = 0; k < 6; ++k) {
                float middle = 0.5 * (lo + hi);
                vec3 q = from + across * middle;
                if (1.0 / q.z > sceneViewDepth(q.xy, sceneDeviceDepth(q.xy))) hi = middle;
                else lo = middle;
            }
            p = from + across * hi;
            float device = sceneDeviceDepth(p.xy);
            float hitDepth = 1.0 / p.z;
            if (device < 1.0 && hitDepth - sceneViewDepth(p.xy, device) < sceneTrace.y) {
                float travelled = length(scenePosition(p.xy, device) - origin);
                vec2 border = (1.0 - abs(p.xy)) * 0.5;
                trust *= smoothstep(0.0, 0.08, min(border.x, border.y));
                trust *= 1.0 - smoothstep(0.7, 1.0, travelled / reach);
                // As wide as the cone of what a rough surface reflects
                float pixels = travelled * roughness * roughness * sceneTrace2.z / hitDepth;
                float mip = clamp(log2(max(pixels, 1.0)), 0.0, sceneTrace2.y);
                return vec4(textureLod(sceneColor, sceneUv(p.xy), mip).rgb, trust);
            }
        }
        last = t;
        lastDepth = rayDepth;
    }
    return vec4(0.0);
}

#endif // MGE_REFLECTIONS_GLSL
