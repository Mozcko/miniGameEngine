#version 450
#extension GL_GOOGLE_include_directive : require

// Like mesh.frag, but discards pixels with alpha < 0.5 (cutout pass: leaves, plants)
#define MGE_CUTOUT
#include "mge/mesh_shading.glsl"
