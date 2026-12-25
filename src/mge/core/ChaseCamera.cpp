#include <mge/core/ChaseCamera.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {

        constexpr float kSlow = 2.0f; // m/s under which where it goes says little

        float dampAlpha(float rate, float dt) {
            return rate <= 0.0f ? 1.0f : 1.0f - std::exp(-rate * dt);
        }

        // Without its vertical part. `fallback` if there's nothing left.
        glm::vec3 flattened(const glm::vec3& direction, const glm::vec3& fallback) {
            const glm::vec3 flat(direction.x, 0.0f, direction.z);
            const float length = glm::length(flat);
            return length > 1e-3f ? flat / length : fallback;
        }

        // Around y, from one horizontal direction towards another
        glm::vec3 turnTowards(const glm::vec3& from, const glm::vec3& to, float share) {
            const float angle =
                std::atan2(from.z * to.x - from.x * to.z, from.x * to.x + from.z * to.z) * share;
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            return glm::normalize(glm::vec3(from.x * c + from.z * s, 0.0f, from.z * c - from.x * s));
        }

    } // namespace

    ChaseCamera::ChaseCamera(const ChaseCameraConfig& initialConfig)
        : m_config(initialConfig), m_fov(initialConfig.fov) {}

    void ChaseCamera::snap(const glm::vec3& position, const glm::quat& rotation) {
        const glm::vec3 ahead = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        m_heading = flattened(ahead, m_heading);
        m_climb = ahead.y;
        m_level = position.y;
        m_haste = 0.0f;
        m_initialized = true;
        place(position);
    }

    void ChaseCamera::update(float dt, const glm::vec3& position, const glm::quat& rotation,
                             const glm::vec3& velocity) {
        if (!m_initialized) {
            snap(position, rotation);
        }
        if (!(dt > 0.0f)) {
            return;
        }
        const glm::vec3 ahead = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 wanted = flattened(ahead, m_heading);
        const float speed = glm::length(velocity);
        // Not in reverse: it would turn around
        if (speed > kSlow && glm::dot(velocity, ahead) > 0.0f) {
            const float share =
                std::clamp(m_config.followVelocity, 0.0f, 1.0f) * std::min(speed / kSlow - 1.0f, 1.0f);
            wanted = turnTowards(wanted, flattened(velocity, wanted), share);
        }
        m_heading = turnTowards(m_heading, wanted, dampAlpha(m_config.turnSmoothing, dt));
        m_climb += (ahead.y - m_climb) * dampAlpha(m_config.turnSmoothing, dt);
        m_level += (position.y - m_level) * dampAlpha(m_config.heightSmoothing, dt);
        const float haste = std::clamp(speed / std::max(m_config.fastSpeed, 1e-3f), 0.0f, 1.0f);
        m_haste += (haste - m_haste) * dampAlpha(m_config.speedSmoothing, dt);
        place(position);
    }

    void ChaseCamera::place(const glm::vec3& position) {
        const glm::vec3 target(position.x, m_level, position.z);
        const float climb = std::clamp(m_climb * m_config.slope, -0.9f, 0.9f);
        glm::vec3 along = glm::normalize(glm::vec3(m_heading.x, climb, m_heading.z));
        if (m_lookBack) {
            along = -along;
        }
        const float distance = m_config.distance + m_config.fastDistance * m_haste;
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 pivot = target + up * m_config.lookHeight;
        glm::vec3 arm = target - along * distance + up * m_config.height - pivot;
        const float length = glm::length(arm);
        if (m_collisionProbe && length > 1e-3f) {
            if (const auto hit = m_collisionProbe(pivot, arm / length, length + m_config.collisionRadius)) {
                const float nearest = std::min(m_config.minDistance, length);
                arm *= std::clamp(*hit - m_config.collisionRadius, nearest, length) / length;
            }
        }
        m_position = pivot + arm;
        m_lookDirection = glm::normalize(pivot + along * m_config.lookAhead - m_position);
        m_fov = m_config.fov + (m_config.fastFov - m_config.fov) * m_haste;
    }

    void ChaseCamera::apply(Transform& transform) const {
        transform.position = m_position;
        transform.rotation = glm::quatLookAt(m_lookDirection, glm::vec3(0.0f, 1.0f, 0.0f));
    }

} // namespace mge
