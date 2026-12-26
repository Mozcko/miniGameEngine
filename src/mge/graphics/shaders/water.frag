#version 450
#extension GL_GOOGLE_include_directive : require

// Water (#526): waves and ripples bend what is seen through it (from the image of the scene, SceneCopy) and what
// it reflects (mge/reflections.glsl). The deeper the ground behind it, the more of its light is lost. Without
// an image it is blended over what is there.
#define MGE_LOCAL_LIGHTS
#define MGE_SHADOWS
#define MGE_ENVIRONMENT
#define MGE_REFLECTIONS
#define MGE_FOG_VOLUME_BINDING 14
#include "mge/lighting.glsl"

#define MGE_WATER_SET 3
#define MGE_WATER_BINDING 3
#include "mge/water.glsl"

layout(location = 0) in vec3 inWorldPosition;
layout(location = 0) out vec4 outColor;

float corner(ivec2 p) {
    uint h = uint(p.x) * 0x9E3779B1u ^ uint(p.y) * 0x85EBCA77u;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h ^= h >> 13;
    return float(h & 0xffffu) / 65535.0;
}

// Smooth noise in [0, 1] and how it changes along x and y
vec3 slopedNoise(vec2 p) {
    ivec2 i = ivec2(floor(p));
    vec2 f = p - floor(p);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec2 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    float a = corner(i);
    float b = corner(i + ivec2(1, 0));
    float c = corner(i + ivec2(0, 1));
    float d = corner(i + ivec2(1, 1));
    float k = a - b - c + d;
    return vec3(a + (b - a) * u.x + (c - a) * u.y + k * u.x * u.y,
                du * (vec2(b - a, c - a) + k * u.yx));
}

// What is smaller than a pixel would only flicker
float visibleDetail(float size, float pixel) { return clamp(size / pixel * 0.5 - 0.5, 0.0, 1.0); }

// Up from the surface: how it rises along x and z
vec2 waterSlope(vec2 xz, float pixel) {
    vec2 slope = vec2(0.0);
    for (int i = 0; i < MGE_WATER_WAVES; ++i) {
        float wavelength = 6.2832 / max(length(waves[i].xy), 1e-4);
        slope += waves[i].xy * (waves[i].w * cos(dot(waves[i].xy, xz) + waves[i].z) *
                                visibleDetail(wavelength, pixel));
    }
    // Ripples: noise of three sizes, each in another direction so that none of them stands out
    float scale = waterRipples.y;
    float time = waterRipples.z;
    vec2 wind = waterWind.xy;
    vec2 side = vec2(-wind.y, wind.x);
    float strength = waterRipples.x * 0.10;
    for (int i = 0; i < 3; ++i) {
        vec2 way = wind + side * (i == 1 ? 0.9 : (i == 2 ? -0.7 : 0.2));
        // Turned, or the grid of the noise would line up
        vec2 p = (i == 1 ? vec2(xz.x * 0.8 - xz.y * 0.6, xz.x * 0.6 + xz.y * 0.8)
                         : (i == 2 ? vec2(xz.x * 0.6 + xz.y * 0.8, xz.y * 0.6 - xz.x * 0.8) : xz));
        vec2 w = i == 1 ? vec2(way.x * 0.8 - way.y * 0.6, way.x * 0.6 + way.y * 0.8)
                        : (i == 2 ? vec2(way.x * 0.6 + way.y * 0.8, way.y * 0.6 - way.x * 0.8) : way);
        vec2 d = slopedNoise(p * scale - w * (time * sqrt(scale) * 0.55)).yz *
                 (strength * visibleDetail(1.0 / scale, pixel));
        slope += i == 1 ? vec2(d.x * 0.8 + d.y * 0.6, d.y * 0.8 - d.x * 0.6)
                        : (i == 2 ? vec2(d.x * 0.6 - d.y * 0.8, d.x * 0.8 + d.y * 0.6) : d);
        scale *= 2.17;
        strength *= 0.85;
    }
    return slope;
}

// Brightness of the lights that the surface mirrors, for its roughness
vec3 glints(PbrSurface s, vec3 v, vec3 worldPosition, float sun) {
    vec3 sum = pbrDirect(s, v, toSun.xyz, sunColor.rgb * sun);
    uint count;
    uint list = localLightsAround(worldPosition, count);
    for (uint i = 0u; i < count; ++i) {
        vec3 l;
        vec3 radiance = localLightRadiance(localLightAt(list, i), worldPosition, s.normal, l);
        sum += pbrDirect(s, v, l, radiance);
    }
    return sum;
}

void main() {
    vec3 position = inWorldPosition;
    vec3 toCamera = cameraPosition.xyz - position;
    float cameraDistance = length(toCamera);
    vec3 v = toCamera / cameraDistance;
    float pixel = max(length(dFdx(position.xz)), length(dFdy(position.xz)));

    vec2 slope = waterSlope(position.xz, pixel);
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    bool below = v.y < 0.0; // The camera is under it
    if (below) n = -n;
    // Far away its parts that face away are hidden behind those that don't
    float facing = dot(n, v);
    if (facing < 0.05) n = normalize(n + v * (0.05 - facing));
    facing = max(dot(n, v), 0.0);

    float sun = sunVisibility(position, vec3(0.0, 1.0, 0.0));
    vec3 up = vec3(0.0, 1.0, 0.0);
    vec3 ambient = diffuseAmbient(up, position);
    vec3 daylit = ambient + sunColor.rgb * (max(toSun.y, 0.0) * sun);
    vec3 deep = waterColor.rgb * daylit;

    // --- Through it ---
    bool image = sceneTrace2.w > 0.5;
    vec3 seen = vec3(0.0);
    vec3 through = vec3(0.0); // How much of its light arrives
    float path = 1e3;         // Metres of water before what is seen
    float depth = 1e3;        // From the surface straight down to the ground
    if (image) {
        vec4 clip = sceneToClip * vec4(position, 1.0);
        vec2 ndc = clip.xy / clip.w;
        float device = sceneDeviceDepth(ndc);
        vec3 ground = scenePosition(ndc, device);
        float straight = max(length(ground - cameraPosition.xyz) - cameraDistance, 0.0);
        depth = abs(position.y - ground.y);
        path = straight;
        // Bent by the slope, and less where the ground is near, so that nothing is torn off at the shore
        vec3 bent = position - vec3(n.x, 0.0, n.z) * (waterAbsorption.w * 0.6 * min(straight, 2.0));
        vec4 bentClip = sceneToClip * vec4(bent, 1.0);
        vec2 bentNdc = bentClip.xy / max(bentClip.w, 1e-3);
        float bentDevice = sceneDeviceDepth(bentNdc);
        float bentPath = length(scenePosition(bentNdc, bentDevice) - cameraPosition.xyz) - cameraDistance;
        if (bentPath > 0.0) { // Else that is something in front of the water
            ndc = bentNdc;
            path = bentPath;
            device = bentDevice;
        }
        seen = textureLod(sceneColor, sceneUv(ndc), 0.0).rgb;
        // From below everything outside is seen through no water at all
        through = below ? vec3(1.0) : exp(-waterAbsorption.rgb * path);
        if (device >= 1.0 && !below) through = vec3(0.0);
    }

    // --- What it reflects ---
    float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
    if (below) { // Beyond 48.6 degrees nothing gets out
        float bentAngle = 1.777 * (1.0 - facing * facing);
        fresnel = bentAngle >= 1.0 ? 1.0 : 0.02 + 0.98 * pow(1.0 - sqrt(1.0 - bentAngle), 5.0);
    }
    fresnel *= waterRipples.w;
    vec3 mirror = deep;
    if (!below) {
        // The rays that would go down meet another wave: as if they had gone up
        vec3 r = reflect(-v, n);
        vec3 lifted = r.y < 0.02 ? normalize(v + normalize(vec3(r.x, 0.02, r.z))) : n;
        // There the waves hide what is behind them, too
        mirror = specularAmbient(lifted, v, position, waterColor.w, smoothstep(-0.04, 0.08, r.y));
    }
    float edge = image && !below ? smoothstep(0.0, 0.06, path) : 1.0; // Not a hard line at the shore
    PbrSurface surface = PbrSurface(vec3(0.0), n, 0.0, waterColor.w, 1.0);
    vec3 shine = below ? vec3(0.0) : glints(surface, v, position, sun) * waterRipples.w;

    // --- Foam where it is shallow ---
    float foam = 0.0;
    if (image && !below && waterFoam.w > 0.0) {
        float near01 = clamp(1.0 - depth / waterFoam.w, 0.0, 1.0);
        vec2 p = position.xz * (waterRipples.y * 3.0);
        float bubbles = slopedNoise(p + slope * 2.0 - waterWind.xy * waterRipples.z * 0.3).x * 0.6 +
                        slopedNoise(p * 2.7 + waterRipples.z * 0.2).x * 0.4;
        foam = smoothstep(0.0, 0.25, near01 - bubbles * 0.85) * smoothstep(0.0, 0.02, path);
    }

    fresnel *= edge;
    // The scene behind already has its fog; all the rest gets that of the surface
    vec3 kept = through * ((1.0 - fresnel) * (1.0 - foam));
    vec3 own = deep * (1.0 - through) * (1.0 - fresnel) + mirror * fresnel + shine * edge;
    own = mix(own, waterFoam.rgb * daylit, foam);
    float fog = calculateFogFactor(position);
    vec4 volume = volumetricFog(position);
    vec3 color = seen * kept + (own * (1.0 - fog) + fogColor.rgb * fog * (1.0 - kept)) * volume.a +
                 volume.rgb * (1.0 - kept);
    float alpha = 1.0;
    if (!image) alpha = clamp(0.75 + 0.25 * fresnel, 0.0, 1.0);
    outColor = vec4(color, alpha);
}
