#version 450
#extension GL_GOOGLE_include_directive : require

// Like mesh_cutout.frag, for meshes of a GpuScene (#521), whose materials come from a table
#define MGE_MATERIAL_TABLE
#define MGE_CUTOUT
#include "mge/mesh_shading.glsl"
