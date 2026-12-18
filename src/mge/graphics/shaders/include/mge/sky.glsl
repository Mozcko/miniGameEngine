// Procedural sky radiance (#35) shared by sky.frag and the environment bake (env_sky.comp, #364): vertical
// gradient by ray.y, sun disc + glow, and hash-based stars above the horizon (no textures).
#ifndef MGE_SKY_GLSL
#define MGE_SKY_GLSL

// Deterministic 3D hash noise for stars
float starHash(vec3 p, float seed) {
    p = fract(p * 0.3183099 + vec3(seed * 0.0013, seed * 0.0027, seed * 0.0041));
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

// Radiance along the normalized world-space ray. sunDirection is the direction the light travels toward;
// sunParams = (sun size as cos radius, glow, stars intensity, stars seed). sunDisc scales the disc (0 leaves it
// out: lighting adds the sun itself) and stars scales the stars.
vec3 proceduralSky(vec3 ray, vec3 zenithColor, vec3 horizonColor, vec3 groundColor, vec3 sunDirection,
                   vec3 sunColor, vec4 sunParams, float sunDisc, float stars) {
    vec3 sky;
    if (ray.y >= 0.0) {
        // Above horizon: smooth transition from horizon to zenith
        float h = clamp(ray.y, 0.0, 1.0);
        float t = pow(1.0 - h, 2.5);
        sky = mix(zenithColor, horizonColor, t);
    } else {
        // Below horizon: smooth transition from horizon to ground
        float g = clamp(-ray.y * 2.0, 0.0, 1.0);
        sky = mix(horizonColor, groundColor, g);
    }

    // Direction toward the sun (light ray travels along sunDirection, sun is at -sunDirection)
    vec3 sunDir = -normalize(sunDirection);
    float cosTheta = dot(ray, sunDir);

    float sunSize = sunParams.x; // cos of angular radius (~0.9995)
    float sunGlow = sunParams.y; // glow intensity (~8.0)

    // Sun disc with subtle antialiasing
    float disc = smoothstep(sunSize - 0.0002, sunSize + 0.0002, cosTheta) * sunDisc;

    // Sun glow around the disc
    float glow = pow(max(cosTheta, 0.0), 16.0) * (sunGlow * 0.1);

    // If looking below the horizon, the ground occludes the sun
    if (ray.y < 0.0) {
        disc = 0.0;
        glow *= clamp(1.0 + ray.y * 5.0, 0.0, 1.0);
    }
    sky += sunColor * (disc * 2.0 + glow);

    // Hash-based stars above the horizon (no textures)
    float starsIntensity = sunParams.z * stars;
    float starsSeed = sunParams.w;
    if (starsIntensity > 0.0 && ray.y > 0.0) {
        vec3 starCoord = ray * 180.0;
        vec3 cell = floor(starCoord);
        vec3 f = fract(starCoord);
        float prob = starHash(cell, starsSeed);
        if (prob > 0.94) {
            vec3 offset = vec3(
                0.15 + 0.7 * starHash(cell + vec3(1.0, 0.0, 0.0), starsSeed),
                0.15 + 0.7 * starHash(cell + vec3(0.0, 1.0, 0.0), starsSeed),
                0.15 + 0.7 * starHash(cell + vec3(0.0, 0.0, 1.0), starsSeed)
            );
            float dist = length(f - offset);
            float brightness = (prob - 0.94) / 0.06;
            float star = smoothstep(0.12, 0.0, dist) * brightness;
            // Atmospheric attenuation near the horizon
            star *= clamp(ray.y * 8.0, 0.0, 1.0);
            sky += vec3(star * starsIntensity);
        }
    }
    return sky;
}

#endif // MGE_SKY_GLSL
