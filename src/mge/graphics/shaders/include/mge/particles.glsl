// Particles on the GPU (#522): GpuParticle in GpuParticles.cpp
#ifndef MGE_PARTICLES_GLSL
#define MGE_PARTICLES_GLSL

struct GpuParticle {
    vec4 positionAge;  // World space, or that of the emitter
    vec4 velocityLife; // Dead once its age reaches its life
    vec4 look;         // x: size, y: rotation, z: spin
};

vec3 rotateBy(vec4 q, vec3 v) {
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

// The particles are in a ring, the oldest at `first`
uint particleSlot(uint first, uint index, uint capacity) {
    uint slot = first + index;
    return slot >= capacity ? slot - capacity : slot;
}

#endif
