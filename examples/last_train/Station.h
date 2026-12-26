#pragma once

#include <mge/procgen/MeshData.h>

#include <glm/glm.hpp>

#include <array>

// The platform, along x, with the wall at the back (-Z) and the rails in front (+Z); and the train
namespace last_train {

    inline constexpr std::array<glm::vec3, 4> kLamps = {
        {{-9.0f, 3.35f, -1.5f}, {-3.0f, 3.35f, -1.5f}, {3.0f, 3.35f, -1.5f}, {9.0f, 3.35f, -1.5f}}};
    inline constexpr float kTrainLength = 24.0f; // Its front looks towards -X; its origin is the open door

    struct Station {
        mge::MeshData solid; // Matt
        mge::MeshData metal;
        mge::MeshData glow; // Lamps, the clock, signals
    };
    Station station();

    struct Train {
        mge::MeshData body;
        mge::MeshData glow; // Windows and headlights
    };
    Train train();

} // namespace last_train
