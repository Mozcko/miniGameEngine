#version 450

// Bloom upsample (#215): 3×3 tent filter of the smaller level, added onto the larger one (additive blending)
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uSource;
layout(set = 3, binding = 0) uniform BloomUp {
    vec4 texel; // xy: 1 / source size, z: radius (in source texels)
} uBloom;

void main() {
    vec2 o = uBloom.texel.xy * uBloom.texel.z;
    vec3 sum = texture(uSource, inUv).rgb * 4.0;
    sum += (texture(uSource, inUv + vec2(-o.x, 0)).rgb + texture(uSource, inUv + vec2(o.x, 0)).rgb +
            texture(uSource, inUv + vec2(0, -o.y)).rgb + texture(uSource, inUv + vec2(0, o.y)).rgb) * 2.0;
    sum += texture(uSource, inUv + vec2(-o.x, -o.y)).rgb + texture(uSource, inUv + vec2(o.x, -o.y)).rgb +
           texture(uSource, inUv + vec2(-o.x, o.y)).rgb + texture(uSource, inUv + vec2(o.x, o.y)).rgb;
    outColor = vec4(sum / 16.0, 1.0);
}
