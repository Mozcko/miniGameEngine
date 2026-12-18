#pragma once

#include <mge/procgen/Image.h>

#include <glm/glm.hpp>

// CPU reference for the split-sum approximation of image-based lighting (#347): the GGX BRDF integral that
// the GPU LUT for IBL (#364) is tested against, as GpuNoiseField is tested against mge::Noise.
namespace mge {

    // Scale and bias applied to F0 by the split-sum approximation: specular ≈ prefiltered * (F0 * x + y), for
    // a view angle NdotV (clamped to [1e-4, 1]) and a perceptual roughness in [0, 1]. GGX importance sampling
    // with `samples` Hammersley points, Smith-Schlick geometry with k = roughness² / 2 (the IBL variant).
    // Deterministic. Source: Brian Karis, "Real Shading in Unreal Engine 4", SIGGRAPH 2013 course notes
    // (IntegrateBRDF).
    glm::vec2 integrateBrdf(float NdotV, float roughness, int samples = 1024);

    // size × size lookup table: pixel (x, y) holds integrateBrdf(NdotV = (x + 0.5) / size,
    // roughness = (y + 0.5) / size) in R (scale) and G (bias); B = 0, A = 1. Row 0 (the top of a written PNG)
    // is roughness ≈ 0. 8-bit, so use integrateBrdf itself where precision matters.
    Image brdfLut(int size = 64, int samples = 1024);

} // namespace mge
