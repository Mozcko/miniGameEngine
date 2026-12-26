// What the shaders of GpuScene (#521) share: the layout of its buffers. See <mge/graphics/GpuScene.h>.
#ifndef MGE_GPU_SCENE_GLSL
#define MGE_GPU_SCENE_GLSL

// Objects tested by one workgroup, as bits of a Block
#define MGE_SCENE_BLOCK 128

struct SceneObject {
    mat4 model;
    uvec4 material; // x: index into the materials
};

struct SceneMaterial {
    vec4 detail;   // x: procedural detail scale, y: intensity
    vec4 flash;    // rgb: colour, a: amount
    vec4 pbr;      // As the Material block of mesh_shading.glsl
    vec4 emissive;
};

// One draw command: the objects that share a mesh and what has to be bound for them
struct SceneDraw {
    vec4 bounds; // Sphere around the mesh; radius 0: unknown
    uint indexCount;
    uint firstIndex;
    int vertexOffset;
    uint firstEntry; // Its objects are a run of the entries
    uint entryCount;
    uint occluder; // 1: opaque, so it may hide others
    uint unused0;
    uint unused1;
};

struct SceneBlock {
    uint drawn[MGE_SCENE_BLOCK / 32];
    uint first; // Objects drawn before this block (cull: those of this block)
    uint unused[3];
};

#endif // MGE_GPU_SCENE_GLSL
