#version 450
// Temporal antialiasing (#523): each frame is drawn a fraction of a pixel aside, and the image is the average of
// the last ones. What was drawn is followed back along its motion; colours that the pixels around it don't have
// now (something else was there) are pulled in to them.
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uScene;
layout(set = 2, binding = 1) uniform sampler2D uHistory;
layout(set = 2, binding = 2) uniform sampler2D uMotion;
layout(set = 2, binding = 3) uniform sampler2D uDepth;
layout(set = 2, binding = 4) uniform sampler2D uOcclusion;

layout(set = 3, binding = 0) uniform Taa {
    vec4 size;   // xy: of the scene, zw: 1 / size
    vec4 params; // x: share of this frame, y: 1 = there is a history, z: 1 = with occlusion
};

// Very bright pixels would win every average: they are weighted down before it and back up after it
vec3 compressed(vec3 c) {
    return c / (1.0 + max(c.r, max(c.g, c.b)));
}
vec3 expanded(vec3 c) {
    return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-4);
}
vec3 toYCoCg(vec3 c) {
    return vec3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b);
}
vec3 fromYCoCg(vec3 c) {
    return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

vec3 scene(ivec2 pixel) {
    vec3 c = max(texelFetch(uScene, pixel, 0).rgb, vec3(0.0));
    if (params.z > 0.5) c *= textureLod(uOcclusion, (vec2(pixel) + 0.5) * size.zw, 0.0).r;
    return min(c, vec3(60000.0));
}

// Catmull-Rom with 9 bilinear samples: a linear filter would blur the image a little more in each frame
vec3 history(vec2 uv) {
    const vec2 position = uv * size.xy;
    const vec2 centre = floor(position - 0.5) + 0.5;
    const vec2 f = position - centre;
    const vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const vec2 w3 = f * f * (-0.5 + 0.5 * f);
    const vec2 w12 = w1 + w2;
    const vec2 at[3] = vec2[](centre - 1.0, centre + w2 / w12, centre + 2.0);
    const vec2 w[3] = vec2[](w0, w12, w3);
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            sum += textureLod(uHistory, vec2(at[x].x, at[y].y) * size.zw, 0.0).rgb * w[x].x * w[y].y;
    return max(sum, vec3(0.0));
}

void main() {
    const ivec2 pixel = ivec2(inUv * size.xy);
    const ivec2 last = ivec2(size.xy) - 1;
    const vec3 now = scene(pixel);
    // The motion of the nearest surface around: the edge of an object moves with it
    ivec2 nearest = pixel;
    float nearestDepth = 2.0;
    vec3 mean = vec3(0.0), squares = vec3(0.0), low = vec3(1e9), high = vec3(-1e9);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const ivec2 p = clamp(pixel + ivec2(x, y), ivec2(0), last);
            const vec3 c = toYCoCg(compressed(scene(p)));
            mean += c;
            squares += c * c;
            low = min(low, c);
            high = max(high, c);
            const float depth = texelFetch(uDepth, p, 0).r;
            if (depth < nearestDepth) {
                nearestDepth = depth;
                nearest = p;
            }
        }
    mean /= 9.0;
    const vec3 deviation = sqrt(max(squares / 9.0 - mean * mean, vec3(0.0)));
    vec2 motion = texelFetch(uMotion, nearest, 0).rg;
    if (all(lessThan(abs(motion * size.xy), vec2(0.001)))) motion = vec2(0.0); // Rounding
    const vec2 from = inUv - motion;
    if (params.y < 0.5 || any(lessThan(from, vec2(0.0))) || any(greaterThan(from, vec2(1.0)))) {
        outColor = vec4(now, 1.0);
        return;
    }
    // Towards the mean until it is inside of the box
    const vec3 own = toYCoCg(compressed(now)); // Always one of the colours that are there
    low = min(max(low, mean - 1.25 * deviation), own);
    high = max(min(high, mean + 1.25 * deviation), own);
    const vec3 middle = 0.5 * (low + high);
    const vec3 extent = 0.5 * (high - low) + 1e-4;
    vec3 before = toYCoCg(compressed(history(from)));
    const vec3 away = abs((before - middle) / extent);
    const float outside = max(away.x, max(away.y, away.z));
    if (outside > 1.0) before = middle + (before - middle) / outside;
    const vec3 mixed = mix(fromYCoCg(before), compressed(now), params.x);
    outColor = vec4(expanded(max(mixed, vec3(0.0))), 1.0);
}
