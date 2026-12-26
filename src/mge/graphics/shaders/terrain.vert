#version 450

// Patches of a heightfield (#525), chosen by TerrainLod: 16 x 16 quads each, an instance per patch. There are
// no vertex buffers: a vertex is its place in the patch, and its height comes from a texture. Before a level
// ends, its odd vertices slide onto the even ones, that is, onto the next level. The same as
// TerrainLod::morph.
layout(set = 0, binding = 0) uniform sampler2D heights;

layout(set = 1, binding = 0) uniform Transforms {
    mat4 viewProjection;
    vec4 origin; // xyz: of the field, w: spacing
    vec4 eye;    // TerrainLod::eye, w: detail
    ivec4 field; // xy: cells, z: the coarsest level, which doesn't morph
    uvec4 patches[240]; // Four each: x and z in 13 bits, and the level
};

layout(location = 0) out vec3 outWorldPosition;
layout(location = 1) out vec3 outLocalPosition; // From the origin of the field

const int kQuads = 16;

float heightAt(ivec2 cell) {
    return texelFetch(heights, cell, 0).r;
}

void main() {
    uint data = patches[gl_InstanceIndex / 4][gl_InstanceIndex % 4];
    int level = int(data >> 26u);
    ivec2 corner = ivec2(gl_VertexIndex % (kQuads + 1), gl_VertexIndex / (kQuads + 1));
    ivec2 vertex = ivec2(data & 0x1fffu, (data >> 13u) & 0x1fffu) * kQuads + corner;
    ivec2 cell = min(vertex << level, field.xy);
    ivec2 even = min((vertex & ~1) << level, field.xy);

    float end = eye.w * float(1 << level);
    float away = length(vec3(vec2(cell) - eye.xz, eye.y));
    float morph = level < field.z ? clamp((away / end - 0.75) / 0.24, 0.0, 1.0) : 0.0;
    vec2 place = mix(vec2(cell), vec2(even), morph);
    float height = mix(heightAt(cell), heightAt(even), morph);

    outLocalPosition = vec3(place.x * origin.w, height, place.y * origin.w);
    outWorldPosition = origin.xyz + outLocalPosition;
    gl_Position = viewProjection * vec4(outWorldPosition, 1.0);
}
