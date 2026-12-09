#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

// Frame-rate independent smoothing (#229). `x = mix(x, target, 0.1f)` every frame converges at different
// speeds at 30 and 144 FPS; these give the same result for the same elapsed time however it is split into
// frames.
namespace mge {

    // Exponential decay towards target: the distance halves every `halfLife` seconds.
    // halfLife <= 0 snaps to the target.
    inline float damp(float current, float target, float halfLife, float dt) {
        if (halfLife <= 0.0f) return target;
        return target + (current - target) * std::exp2(-dt / halfLife);
    }
    inline glm::vec2 damp(const glm::vec2& current, const glm::vec2& target, float halfLife, float dt) {
        if (halfLife <= 0.0f) return target;
        return target + (current - target) * std::exp2(-dt / halfLife);
    }
    inline glm::vec3 damp(const glm::vec3& current, const glm::vec3& target, float halfLife, float dt) {
        if (halfLife <= 0.0f) return target;
        return target + (current - target) * std::exp2(-dt / halfLife);
    }

    // Rotation version of damp (slerp with the same factor, shortest path)
    inline glm::quat dampRotation(const glm::quat& current, const glm::quat& target, float halfLife,
                                  float dt) {
        if (halfLife <= 0.0f) return target;
        const float t = 1.0f - std::exp2(-dt / halfLife);
        glm::quat to = target;
        if (glm::dot(current, to) < 0.0f) to = -to;
        return glm::normalize(glm::slerp(current, to, t));
    }

    // Critically damped spring towards target, reaching it in about `smoothTime` seconds without
    // overshooting. `velocity` is the caller's state (keep it between calls, start at 0). Formula from Game
    // Programming Gems 4, ch. 1.10 ("Critically Damped Ease-In/Ease-Out Smoothing").
    inline float smoothDamp(float current, float target, float& velocity, float smoothTime, float dt,
                            float maxSpeed = std::numeric_limits<float>::infinity()) {
        if (dt <= 0.0f) return current;
        smoothTime = std::max(smoothTime, 1e-4f);
        const float omega = 2.0f / smoothTime;
        const float x = omega * dt;
        const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
        const float maxChange = maxSpeed * smoothTime;
        const float change = std::clamp(current - target, -maxChange, maxChange);
        const float clampedTarget = current - change;
        const float temp = (velocity + omega * change) * dt;
        velocity = (velocity - omega * temp) * decay;
        float result = clampedTarget + (change + temp) * decay;
        // Never overshoot the original target
        if ((target - current > 0.0f) == (result > target)) {
            result = target;
            velocity = (result - target) / dt;
        }
        return result;
    }

    inline glm::vec3 smoothDamp(const glm::vec3& current, const glm::vec3& target, glm::vec3& velocity,
                                float smoothTime, float dt,
                                float maxSpeed = std::numeric_limits<float>::infinity()) {
        if (dt <= 0.0f) return current;
        smoothTime = std::max(smoothTime, 1e-4f);
        const float omega = 2.0f / smoothTime;
        const float x = omega * dt;
        const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
        glm::vec3 change = current - target;
        const float maxChange = maxSpeed * smoothTime;
        const float len = glm::length(change);
        if (len > maxChange && len > 0.0f) change *= maxChange / len;
        const glm::vec3 clampedTarget = current - change;
        const glm::vec3 temp = (velocity + omega * change) * dt;
        velocity = (velocity - omega * temp) * decay;
        glm::vec3 result = clampedTarget + (change + temp) * decay;
        // Never overshoot the original target
        if (glm::dot(target - current, result - target) > 0.0f) {
            result = target;
            velocity = glm::vec3(0.0f);
        }
        return result;
    }

} // namespace mge
