#pragma once

#include <mge/gltf/GltfModel.h>

#include <glm/glm.hpp>

// Characters of pure code (#541), as if they came from a glTF file: a skin of 24 joints with clips, and a
// face with morph targets. They look towards +Z, and stand on their origin.
namespace last_train {

    struct PersonDesc {
        glm::vec3 skin{0.86f, 0.62f, 0.5f};
        glm::vec3 hair{0.12f, 0.07f, 0.05f};
        glm::vec3 eyes{0.2f, 0.32f, 0.38f};
        glm::vec3 lips{0.62f, 0.32f, 0.29f};
        glm::vec3 top{0.3f, 0.3f, 0.35f};
        glm::vec3 collar{0.8f, 0.78f, 0.72f};
        glm::vec3 trousers{0.12f, 0.13f, 0.18f};
        glm::vec3 shoes{0.07f, 0.05f, 0.05f};
        float shoulders = 1.0f; // How wide
        bool ponytail = false;  // On the joints hair1, hair2 and hair3
        bool longCoat = false;
    };

    // Clips: idle, sit, stand_up, walk (1.5 m/s), wave, nod.
    // Morph targets: blink, squint, browUp, browDown, browSad, jawOpen, smile, frown, wide, round
    mge::GltfModel person(const PersonDesc& desc);

} // namespace last_train
