#version 450
#extension GL_GOOGLE_include_directive : require

// Like mesh.frag, for meshes of a GpuScene (#521), whose materials come from a table
#define MGE_MATERIAL_TABLE
#include "mge/mesh_shading.glsl"
