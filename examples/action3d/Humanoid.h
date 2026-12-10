#pragma once

#include <mge/gltf/GltfModel.h>

#include <glm/glm.hpp>

// Procedural characters for the action3d slice (#225): a humanoid built in code as a skinned glTF model – one
// box per bone, every vertex fully weighted to its bone – with the clips the game needs. This exercises the
// same path as a .glb from a modelling tool (uploadModel → instantiateModel → skin clips → GPU skinning)
// without asset files.
namespace action3d {

    // Clip indices (the order of GltfModel::animations, and of the skin's clips after upload)
    inline constexpr int kIdle = 0, kRun = 1, kRoll = 2, kLight = 3, kHeavy = 4, kHit = 5, kDeath = 6,
                         kClipCount = 7;

    struct HumanoidStyle {
        glm::vec4 body{0.25f, 0.35f, 0.6f, 1.0f};
        glm::vec4 skin{0.95f, 0.8f, 0.65f, 1.0f};
        glm::vec4 legs{0.2f, 0.18f, 0.2f, 1.0f};
        glm::vec4 blade{0.85f, 0.88f, 0.95f, 1.0f};
        float bulk = 1.0f; // Width of torso and limbs (skeletons are thinner)
    };

    // Clip durations match action3d::Rules (roll 0.6 s, light 0.55 s, heavy 1.0 s, hit 0.4 s)
    mge::GltfModel buildHumanoid(const HumanoidStyle& style);

} // namespace action3d
