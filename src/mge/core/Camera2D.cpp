#include <mge/core/Camera2D.h>

#include <mge/core/Random.h>
#include <mge/core/math/Smoothing.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {

        glm::vec2 rotate(const glm::vec2& v, float angle) {
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            return {v.x * c - v.y * s, v.x * s + v.y * c};
        }

        // Smooth 1D value noise in [-1, 1]: random values at integer times, smoothstep in between
        float smoothNoise(float t, std::uint32_t seed) {
            const float base = std::floor(t);
            const auto valueAt = [&](float x) {
                const std::uint32_t h = hash2i(static_cast<std::int32_t>(x), 0, seed);
                return static_cast<float>(h) / 4294967295.0f * 2.0f - 1.0f;
            };
            const float f = t - base;
            const float smooth = f * f * (3.0f - 2.0f * f);
            return valueAt(base) + (valueAt(base + 1.0f) - valueAt(base)) * smooth;
        }

        float clampAxis(float value, float halfView, float lo, float hi) {
            if (hi - lo <= 2.0f * halfView) return (lo + hi) * 0.5f; // Level smaller than the view: centre it
            return std::clamp(value, lo + halfView, hi - halfView);
        }

    } // namespace

    glm::vec2 Camera2D::viewCenter() const {
        glm::vec2 center = position + m_shakeOffset;
        if (pixelPerfect && zoom > 0.0f) center = glm::round(center * zoom) / zoom;
        return center;
    }

    glm::vec2 Camera2D::worldToScreen(const glm::vec2& world) const {
        return rotate(world - viewCenter(), rotation) * zoom + viewport * 0.5f;
    }

    glm::vec2 Camera2D::screenToWorld(const glm::vec2& screen) const {
        const float z = zoom > 0.0f ? zoom : 1.0f;
        return rotate((screen - viewport * 0.5f) / z, -rotation) + viewCenter();
    }

    Rect2 Camera2D::visibleBounds() const {
        const glm::vec2 corners[4] = {screenToWorld({0.0f, 0.0f}), screenToWorld({viewport.x, 0.0f}),
                                      screenToWorld({0.0f, viewport.y}), screenToWorld(viewport)};
        Rect2 r{corners[0], corners[0]};
        for (const glm::vec2& c : corners) {
            r.min = glm::min(r.min, c);
            r.max = glm::max(r.max, c);
        }
        return r;
    }

    void Camera2D::applyBounds() {
        if (!clampToBounds || zoom <= 0.0f) return;
        // Half the view in world units (rotation is ignored for the clamp: use the unrotated box)
        const glm::vec2 halfView = viewport * 0.5f / zoom;
        position.x = clampAxis(position.x, halfView.x, bounds.min.x, bounds.max.x);
        position.y = clampAxis(position.y, halfView.y, bounds.min.y, bounds.max.y);
    }

    void Camera2D::follow(const glm::vec2& target, float dt) {
        // Where the camera must be so the target is back inside the deadzone
        glm::vec2 desired = position;
        for (int axis = 0; axis < 2; ++axis) {
            const float offset = target[axis] - position[axis];
            const float half = deadzoneHalfSize[axis];
            if (offset > half) desired[axis] = target[axis] - half;
            if (offset < -half) desired[axis] = target[axis] + half;
        }
        position = damp(position, desired, followHalfLife, dt);
        applyBounds();
    }

    void Camera2D::shake(float intensity, float duration, std::uint32_t seed) {
        if (intensity <= 0.0f || duration <= 0.0f) return;
        m_shakeIntensity = intensity;
        m_shakeDuration = duration;
        m_shakeRemaining = duration;
        m_shakeTime = 0.0f;
        m_shakeSeed = seed;
    }

    void Camera2D::update(float dt) {
        if (dt <= 0.0f) return;
        if (m_shakeRemaining <= 0.0f) {
            m_shakeOffset = glm::vec2(0.0f);
            return;
        }
        m_shakeRemaining = std::max(m_shakeRemaining - dt, 0.0f);
        m_shakeTime += dt;
        // Quadratic fade: strong at the start, settling smoothly to exactly 0
        const float fade = m_shakeRemaining / m_shakeDuration;
        const float amount = m_shakeIntensity * fade * fade;
        constexpr float kFrequency = 25.0f; // Noise samples per second
        const float t = m_shakeTime * kFrequency;
        m_shakeOffset =
            glm::vec2(smoothNoise(t, m_shakeSeed), smoothNoise(t, m_shakeSeed ^ 0x9E3779B9u)) * amount;
    }

} // namespace mge
