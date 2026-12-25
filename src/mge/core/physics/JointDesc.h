#pragma once

#include <glm/glm.hpp>

#include <cstdint>

// The joints between rigid bodies, for both solvers: PhysicsWorld (mge_physics, #509) and JoltWorld
// (mge_jolt, #222). A game that switches between them keeps its descriptions.
namespace mge {

    struct JointId {
        std::uint32_t value = 0xffffffffu;
        bool valid() const { return value != 0xffffffffu; }
        bool operator==(const JointId& o) const { return value == o.value; }
        bool operator!=(const JointId& o) const { return value != o.value; }
    };

    // Anchors and axes are in world space at creation (as in an editor). A joint goes from body `a` to body
    // `b`, or to the world if there is no `b`. Angles, distances and motors say how `a` moves as seen from
    // `b`.
    struct JointCommon {
        // > 0: the joint is removed when it has to pull harder than this (N) during a step. brokenJoints()
        // lists it once.
        float breakForce = 0.0f;
        // PhysicsWorld only: whether the two bodies also collide with each other. In JoltWorld they do,
        // unless they share BodyDesc::collisionGroup.
        bool collideConnected = false;
    };
    struct FixedJointDesc : JointCommon {};
    struct HingeJointDesc : JointCommon {
        glm::vec3 anchor{0.0f};
        glm::vec3 axis{0.0f, 0.0f, 1.0f};
        float minAngle = -3.14159265f, maxAngle = 3.14159265f; // Radians; the full range = no limits
        bool motor = false;
        float motorSpeed = 0.0f;     // rad/s (around axis)
        float maxMotorTorque = 1e4f; // N·m
    };
    struct SliderJointDesc : JointCommon {
        glm::vec3 anchor{0.0f};
        glm::vec3 axis{1.0f, 0.0f, 0.0f};
        float minDistance = -1e6f, maxDistance = 1e6f;
        bool motor = false;
        float motorSpeed = 0.0f;    // m/s
        float maxMotorForce = 1e4f; // N
    };
    struct BallJointDesc : JointCommon {
        glm::vec3 anchor{0.0f};
    };
    struct ConeJointDesc : JointCommon { // Ball joint whose swing is limited to a cone around twistAxis
        glm::vec3 anchor{0.0f};
        glm::vec3 twistAxis{0.0f, 1.0f, 0.0f};
        float coneAngle = 0.785398f; // Half angle, radians
        float twistMin = -0.785398f, twistMax = 0.785398f;
    };
    struct DistanceJointDesc : JointCommon {
        glm::vec3 anchorA{0.0f}, anchorB{0.0f};
        float minDistance = -1.0f, maxDistance = -1.0f; // < 0: the distance at creation
        float frequency = 0.0f;                         // Hz; > 0 makes the limits a spring
        float damping = 0.0f;                           // 0..1
    };

} // namespace mge
