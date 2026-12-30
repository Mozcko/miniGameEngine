#version 450

// Screen-space ambient occlusion (#366), at half resolution: view-space position from the scene depth, normal
// from the depth of the neighbours (the side with the smaller step, so silhouettes don't smear), then a
// hemisphere of samples around the normal, each checked against the depth buffer with a range falloff.
// Output R: ambient visibility (1 = open, 0 = fully occluded). Background (depth 1) stays 1.
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uDepth;

layout(set = 3, binding = 0) uniform Ssao {
    mat4 projection;
    mat4 inverseProjection;
    vec4 params; // x: radius (view units), y: intensity, z: bias, w: sample count
    vec4 texel;  // xy: 1 / depth size, zw: output size in pixels
} uSsao;

vec3 viewPosition(vec2 uv, float depth) {
    vec4 p = uSsao.inverseProjection * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    return p.xyz / p.w;
}

vec3 viewPositionAt(vec2 uv) {
    return viewPosition(uv, textureLod(uDepth, uv, 0.0).r);
}

// Interleaved gradient noise (Jimenez 2014): per-pixel rotation of the sample spiral
float gradientNoise(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

// The middle of the depth texel that holds uv. A pixel at half resolution has its middle on the corner of four
// texels, where rounding picks one or another from pixel to pixel: a quarter of a texel less makes it always the same
vec2 texelCentre(vec2 uv) {
    return (floor(uv / uSsao.texel.xy - 0.25) + 0.5) * uSsao.texel.xy;
}

void main() {
    vec2 centre = texelCentre(inUv);
    float depth = textureLod(uDepth, centre, 0.0).r;
    if (depth >= 1.0) {
        outColor = vec4(1.0);
        return;
    }
    vec3 p = viewPosition(centre, depth);
    vec2 t = uSsao.texel.xy;
    vec3 right = viewPositionAt(centre + vec2(t.x, 0.0)) - p;
    vec3 left = p - viewPositionAt(centre - vec2(t.x, 0.0));
    vec3 down = viewPositionAt(centre + vec2(0.0, t.y)) - p;
    vec3 up = p - viewPositionAt(centre - vec2(0.0, t.y));
    vec3 dx = abs(right.z) < abs(left.z) ? right : left;
    vec3 dy = abs(down.z) < abs(up.z) ? down : up;
    vec3 n = normalize(cross(dy, dx));
    if (dot(n, p) > 0.0) n = -n; // Face the camera (at the origin)

    vec3 helper = abs(n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(helper, n));
    vec3 bitangent = cross(n, tangent);

    float radius = uSsao.params.x;
    float bias = uSsao.params.z;
    int count = int(uSsao.params.w);
    float rotation = gradientNoise(inUv * uSsao.texel.zw) * 6.2831853;
    float occlusion = 0.0;
    for (int i = 0; i < count; ++i) {
        float f = (float(i) + 0.5) / float(count);
        float cosTheta = sqrt(1.0 - f); // Cosine-weighted hemisphere
        float sinTheta = sqrt(f);
        float phi = float(i) * 2.39996323 + rotation; // Golden-angle spiral
        float scale = mix(0.15, 1.0, f * f);          // More samples near the point
        vec3 offset = (tangent * (cos(phi) * sinTheta) + bitangent * (sin(phi) * sinTheta) + n * cosTheta) *
                      (radius * scale);
        vec3 s = p + offset;
        vec4 clip = uSsao.projection * vec4(s, 1.0);
        if (clip.w <= 0.0) continue;
        vec2 uv = vec2(clip.x / clip.w * 0.5 + 0.5, 0.5 - clip.y / clip.w * 0.5);
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;
        float sceneZ = viewPositionAt(texelCentre(uv)).z;
        float range = smoothstep(0.0, 1.0, radius / max(abs(p.z - sceneZ), 1e-4));
        occlusion += (sceneZ >= s.z + bias ? 1.0 : 0.0) * range;
    }
    float visibility = clamp(1.0 - occlusion / float(max(count, 1)) * uSsao.params.y, 0.0, 1.0);
    outColor = vec4(visibility, visibility, visibility, 1.0);
}
