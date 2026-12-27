#pragma once

#include <cstdint>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace mge {

    // How a camera moves by itself (#547): in the hands of somebody, or after a blow. Functions of the time,
    // so that a replay, or going to a moment of a cutscene, gives the same picture.
    //
    //     const CameraSway sway = cameraNoise(CameraNoise::handheld(), seconds);
    //     transform.position += transform.rotation * sway.position;
    //     transform.rotation = transform.rotation * sway.rotation;

    // In the axes of the camera
    struct CameraSway {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };

    struct CameraNoise {
        float degrees = 0.0f;   // As far as it turns, more or less; it rolls half of it
        float metres = 0.0f;    // As far as it moves
        float hertz = 0.5f;     // How often it goes from one side to the other
        std::uint32_t seed = 0; // Each one moves in its own way

        // 1: a calm person. 3: somebody who runs
        static CameraNoise handheld(float strength = 1.0f, std::uint32_t seed = 0);
        bool still() const { return degrees == 0.0f && metres == 0.0f; }
    };
    CameraSway cameraNoise(const CameraNoise& noise, float seconds);

    // `strength`: 1, an explosion near by. `seconds` since it; it's over after `duration`
    CameraSway cameraShake(float strength, float seconds, float duration = 0.6f, std::uint32_t seed = 0);

    // One after the other
    CameraSway operator+(const CameraSway& a, const CameraSway& b);

} // namespace mge
