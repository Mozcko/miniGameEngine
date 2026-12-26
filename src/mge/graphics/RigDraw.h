#pragma once

#include <mge/core/2d/Rig2D.h>

#include <glm/glm.hpp>

namespace mge {

    class Batch2D;
    class Texture2D;

    struct RigDraw {
        glm::vec2 position{0.0f}; // Of the rig's origin (the feet, usually). Pixels, y down
        float rotation = 0.0f;    // Radians, clockwise on screen
        glm::vec2 scale{1.0f};    // Below 0 mirrors: {-1, 1} looks the other way
        glm::vec4 tint{1.0f};
        bool nearest = false;
        const Texture2D* normalMap = nullptr; // Laid out as the texture (SpriteDraw::normalMap)

        // From the rig's space to the batch's, for what the character holds:
        // `transformPoint2D(draw.place(), player.jointTip("hand"))`
        glm::mat3x2 place() const { return affine2D(position, rotation, scale); }
    };

    // Draws a character as it was at its last update (#534). All of it is on one texture: one draw call,
    // shared with every other sprite of that texture
    void drawRig2D(Batch2D& batch, const Texture2D* texture, const RigPlayer2D& player,
                   const RigDraw& draw = {});
    // Without a player: a pose from sampleRig or evaluateRigAnimator, and its rigJointMatrices
    void drawRig2D(Batch2D& batch, const Texture2D* texture, const Rig2D& rig, const RigPose2D& pose,
                   const std::vector<glm::mat3x2>& joints, const RigDraw& draw = {});

} // namespace mge
