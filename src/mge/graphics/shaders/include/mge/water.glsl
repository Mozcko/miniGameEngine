// What water.vert and water.frag share (#526): WaterMaterial, as MeshRenderer::drawWater packs it
#ifndef MGE_WATER_GLSL
#define MGE_WATER_GLSL

#define MGE_WATER_WAVES 6

layout(set = MGE_WATER_SET, binding = MGE_WATER_BINDING) uniform Water {
    mat4 waterViewProjection;
    mat4 waterModel;
    vec4 waves[MGE_WATER_WAVES]; // WaterWaves::Component: xy: wave, z: phase, w: amplitude
    vec4 waterColor;      // rgb: light that deep water gives back, w: roughness
    vec4 waterAbsorption; // rgb: per metre, w: refraction
    vec4 waterFoam;       // rgb: colour, w: on this many metres of depth
    vec4 waterRipples;    // x: strength, y: 1 / size, z: time, w: how much is reflected
    vec4 waterWind;       // xy: where the ripples go
};

#endif // MGE_WATER_GLSL
