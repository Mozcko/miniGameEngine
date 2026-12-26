#ifndef MGE_LIGHTING_2D_GLSL
#define MGE_LIGHTING_2D_GLSL
// The light of Lighting2D (#529), for a fragment shader. The same as Lighting2D::lightAt: change them
// together. Define MGE_LIGHTING_2D_BINDING first: the first of three storage buffers in set 2.

struct Light2D {
    vec4 place;  // Position, range, height
    vec4 color;  // × intensity; softness
    vec4 cone;   // Direction, cosine of the inner and outer angle
    vec4 shadow; // x: row, or -1
};
layout(std430, set = 2, binding = MGE_LIGHTING_2D_BINDING) readonly buffer Lights2D {
    Light2D lights2D[];
};
layout(std430, set = 2, binding = MGE_LIGHTING_2D_BINDING + 1) readonly buffer Cells2D {
    uint cells2D[]; // For each cell: where its lights start in here, and how many they are
};
layout(std430, set = 2, binding = MGE_LIGHTING_2D_BINDING + 2) readonly buffer Shadows2D {
    vec2 shadows2D[]; // Where the light starts to get weaker, and where it ends
};
layout(set = 3, binding = 0) uniform Lighting2D {
    vec4 view2D;    // Its corner, 1 / size
    vec4 ambient2D; // w: columns of the shadows
    ivec4 cellCount2D;
};

const float kTwoPi2D = 6.28318530718;
const int kShadowTaps2D = 8;

float litColumn2D(int row, int column, float distance) {
    int columns = int(ambient2D.w);
    vec2 hit = shadows2D[row * columns + (column + columns) % columns];
    return 1.0 - smoothstep(hit.x, hit.y, distance);
}

float shadow2D(Light2D light, vec2 offset, float distance) {
    if (light.shadow.x < 0.0 || distance <= 1e-4) return 1.0;
    int row = int(light.shadow.x);
    float scale = ambient2D.w / kTwoPi2D;
    float center = (atan(offset.y, offset.x) + 0.5 * kTwoPi2D) * scale - 0.5;
    float width = min(light.color.w / distance, 0.5) * scale;
    float sum = 0.0;
    for (int i = 0; i < kShadowTaps2D; i++) {
        float at = center + ((float(i) + 0.5) / float(kShadowTaps2D) - 0.5) * width;
        float low = floor(at);
        sum += mix(litColumn2D(row, int(low), distance), litColumn2D(row, int(low) + 1, distance), at - low);
    }
    return sum / float(kShadowTaps2D);
}

// normal: x right, y down, z to the camera
vec3 light2D(vec2 world, vec3 normal) {
    vec3 sum = ambient2D.rgb;
    ivec2 cell = clamp(ivec2((world - view2D.xy) * view2D.zw * vec2(cellCount2D.xy)), ivec2(0),
                       cellCount2D.xy - 1);
    int index = (cell.y * cellCount2D.x + cell.x) * 2;
    uint first = cells2D[index];
    uint count = cells2D[index + 1];
    for (uint i = 0u; i < count; i++) {
        Light2D light = lights2D[cells2D[first + i]];
        vec2 offset = world - light.place.xy;
        float distance = length(offset);
        float x = clamp(1.0 - (distance * distance) / (light.place.z * light.place.z), 0.0, 1.0);
        float strength = x * x;
        if (light.cone.z > -1.0) {
            float along = distance > 1e-4 ? dot(offset, light.cone.xy) / distance : 1.0;
            strength *= smoothstep(light.cone.w, light.cone.z, along);
        }
        if (light.place.w > 0.0) strength *= max(dot(normal, normalize(vec3(-offset, light.place.w))), 0.0);
        if (strength <= 0.0) continue;
        sum += light.color.rgb * strength * shadow2D(light, offset, distance);
    }
    return sum;
}
#endif
