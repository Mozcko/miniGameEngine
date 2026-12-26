#version 450

// The textures of a DecalMaterial, into its layers of DecalSet's two (#524)
layout(set = 2, binding = 0) uniform sampler2D first;  // Albedo, or normal
layout(set = 2, binding = 1) uniform sampler2D second; // Metallic-roughness
layout(set = 3, binding = 0) uniform Params {
    vec4 params; // x: 1 / size, y: 1 = the surface, else the colour, z: 1 = has a normal map
};
layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = gl_FragCoord.xy * params.x;
    vec4 a = texture(first, uv);
    if (params.y > 0.5) {
        outColor = vec4(params.z > 0.5 ? a.xy : vec2(0.5), texture(second, uv).gb);
    } else {
        outColor = vec4(a.rgb * a.a, a.a); // Or what is transparent would colour the edges
    }
}
