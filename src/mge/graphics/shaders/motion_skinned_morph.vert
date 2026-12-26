#version 450
#extension GL_GOOGLE_include_directive : require
// Motion vectors (#523): see motion.glsl
#define MGE_MOTION_SKINNED
#define MGE_MOTION_MORPHED
#include "mge/motion.glsl"
