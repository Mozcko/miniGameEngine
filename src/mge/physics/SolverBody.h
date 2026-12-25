#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace mge {

    // A body during the substeps of RotatingBodies, for its contacts and joints. Internal to mge_physics: not
    // installed.
    struct SolverBody {
        glm::vec3 velocity{0.0f};
        glm::vec3 angularVelocity{0.0f};
        glm::vec3 moved{0.0f}; // Since the start of the step
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat turned{1.0f, 0.0f, 0.0f, 0.0f}; // Since the start of the step
        glm::mat3 drift{0.0f};                    // turned as a matrix, minus the identity
        glm::mat3 inverseInertia{0.0f};
        glm::vec3 inertia{0.0f}; // Around its own axes
        glm::vec3 acceleration{0.0f};
        glm::vec3 torque{0.0f};
        float inverseMass = 0.0f;
        float linearDamping = 0.0f;
        float angularDamping = 0.0f;
        float coreRadius = 0.0f; // Sphere around the center that never enters the ground
        bool turns = false;
        bool gyroscopic = false;
        bool nearVoxels = false;
        bool onGround = false; // Doesn't rotate, and rests on something that doesn't either
    };

    // A constraint that gives way like a spring with a damper, whatever the masses
    struct Softness {
        float biasRate = 0.0f;
        float massScale = 1.0f;
        float impulseScale = 0.0f;

        // Stiffness (Hz), damping (1 = critical) and length of a substep (s)
        static Softness of(float frequency, float damping, float h) {
            const float omega = 2.0f * 3.14159265f * frequency;
            const float a1 = 2.0f * damping + h * omega;
            const float a2 = h * omega * a1;
            const float a3 = 1.0f / (1.0f + a2);
            return {omega / a1, a2 * a3, a3};
        }
    };

} // namespace mge
