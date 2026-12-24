#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace mge {
    struct CapsuleCharacterController;
    struct CharacterInput;
} // namespace mge

namespace mge::narrative {

    struct MovementLatchSettings {
        float deadzone = 0.2f; // Input length below this releases the latch
        float releaseAngleDegrees =
            45.f; // Re-aiming the stick/keys this far from the latched input releases it
    };

    // Camera-relative movement that survives camera cuts (#411). Input x = right, y = forward (W). The move
    // basis is the camera's forward and right flattened onto XZ; after a cut, the previous basis stays
    // latched while the player keeps holding the same direction, so holding W across a 180° cut keeps walking
    // the same way. Releasing the input (below the deadzone) or turning it past releaseAngleDegrees picks up
    // the new camera.
    class MovementLatch {
    public:
        explicit MovementLatch(MovementLatchSettings settings = {}) : m_settings(settings) {}

        // Returns the world-space XZ move vector (length = input length, clamped to 1)
        glm::vec3 update(const glm::vec2& input, const glm::quat& cameraRotation, bool cameraCut);

        bool latched() const { return m_latched; }
        void reset();

    private:
        struct Basis {
            glm::vec3 forward{0.0f, 0.0f, -1.0f};
            glm::vec3 right{1.0f, 0.0f, 0.0f};
        };
        static Basis basisOf(const glm::quat& rotation, const Basis& fallback);

        MovementLatchSettings m_settings;
        Basis m_current;
        Basis m_latchedBasis;
        glm::vec2 m_latchedInput{0.0f};
        bool m_latched = false;
        bool m_hasCamera = false;
    };

    // Writes a world-space move vector into a capsule character's moveForward/moveRight (relative to its yaw)
    void setWorldMove(const CapsuleCharacterController& controller, const glm::vec3& worldMove,
                      CharacterInput& input);

} // namespace mge::narrative
