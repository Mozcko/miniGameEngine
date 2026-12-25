#include <mge/narrative/MovementLatch.h>

#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CharacterController.h>

#include <cmath>

namespace mge::narrative {

    MovementLatch::Basis MovementLatch::basisOf(const glm::quat& rotation, const Basis& fallback) {
        glm::vec3 forward = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        forward.y = 0.0f;
        if (glm::dot(forward, forward) < 1e-8f) {
            // Looking straight down or up: use the camera's up vector as "forward on screen"
            forward = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
            forward.y = 0.0f;
            if (glm::dot(forward, forward) < 1e-8f) return fallback;
        }
        Basis basis;
        basis.forward = glm::normalize(forward);
        basis.right = glm::vec3(-basis.forward.z, 0.0f, basis.forward.x); // forward × up
        return basis;
    }

    void MovementLatch::reset() {
        m_latched = false;
        m_hasCamera = false;
        m_latchedInput = glm::vec2(0.0f);
    }

    glm::vec3 MovementLatch::update(const glm::vec2& input, const glm::quat& cameraRotation, bool cameraCut) {
        const Basis previous = m_current;
        const bool hadCamera = m_hasCamera;
        m_current = basisOf(cameraRotation, m_current);
        m_hasCamera = true;

        const float length = glm::length(input);
        if (length < m_settings.deadzone) {
            m_latched = false;
            return glm::vec3(0.0f);
        }
        const glm::vec2 direction = input / length;

        if (cameraCut && hadCamera && !m_latched) {
            m_latched = true;
            m_latchedBasis = previous;
            m_latchedInput = direction;
        } else if (m_latched) {
            const float cosine = glm::dot(direction, m_latchedInput);
            if (cosine < std::cos(glm::radians(m_settings.releaseAngleDegrees))) m_latched = false;
        }

        const Basis& basis = m_latched ? m_latchedBasis : m_current;
        const glm::vec2 clamped = length > 1.0f ? direction : input;
        return basis.right * clamped.x + basis.forward * clamped.y;
    }

    void setWorldMove(const CapsuleCharacterController& controller, const glm::vec3& worldMove,
                      CharacterInput& input) {
        input.moveForward = glm::dot(worldMove, controller.flatForward());
        input.moveRight = glm::dot(worldMove, controller.right());
    }

} // namespace mge::narrative
