#pragma once

#include <mge/core/Particles.h>
#include <mge/graphics/Batch2D.h>

#include <glm/glm.hpp>

// Drawing particles (#213). 2D: one Batch2D quad per particle (x/y of the particle position, y down, in the
// batch's logical pixels after `pixelsPerUnit` and `offset`).
namespace mge {

    class Texture2D;

    struct ParticleDraw2DOptions {
        const Texture2D* texture = nullptr; // nullptr: plain coloured squares (no rotation)
        glm::ivec2 sheetGrid{1, 1}; // Sprite-sheet columns × rows (frames row by row from the top-left)
        float pixelsPerUnit = 1.0f;
        glm::vec2 offset{0.0f}; // Added after scaling (camera / screen placement)
        bool nearest = false;
    };

    // Appends the living particles (oldest first is not guaranteed). Additive emitters are drawn with alpha
    // blending here (Batch2D has one blend mode); bright colours with low alpha look close.
    void drawParticles2D(Batch2D& batch, const ParticleEmitter& emitter,
                         const ParticleDraw2DOptions& options = {});

} // namespace mge
