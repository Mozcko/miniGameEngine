#pragma once

#include <mge/core/Water.h>

#include <glm/glm.hpp>

namespace mge {

    // A surface of water (#526), for MeshRenderer::drawWater. It lies along x and z; give it a mesh with
    // vertices every metre or so if its waves should be seen from the side (procgen::plane).
    struct WaterMaterial {
        WaterWaves waves;
        glm::vec3 color{0.01f, 0.09f, 0.11f};      // Light that deep water gives back
        glm::vec3 absorption{0.45f, 0.11f, 0.08f}; // Of the light of what is under it, lost per metre. 0:
                                                   // like glass; 1.5 and more: muddy
        float refraction = 1.0f;                   // How much the waves bend what is under it. 0: not at all
        float ripples = 1.0f;                      // Strength of the small waves that only the light shows
        float rippleSize = 1.5f;                   // Of the largest of them, in metres
        float roughness = 0.08f;                   // Of what is mirrored: small for a small sharp sun
        float reflection = 1.0f;                   // How much is mirrored
        bool screenReflections = true;             // Also what else is in view (below: refraction)
        glm::vec3 foamColor{0.85f, 0.9f, 0.92f};
        float foam = 0.25f; // Where the water is less deep than this, in metres. 0: none
    };

} // namespace mge
