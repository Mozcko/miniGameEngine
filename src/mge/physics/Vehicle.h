#pragma once

#include <mge/core/ecs/Entity.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstddef>
#include <vector>

namespace mge {

    // A wheel of a Vehicle: a few rays that look for the ground, a spring and a tire. In the space of the
    // body: x right, y up, -z forward.
    struct VehicleWheel {
        glm::vec3 attach{0.0f}; // Where its center is with the spring fully compressed
        float radius = 0.35f;
        float suspensionLength = 0.3f; // Travel of the center below `attach`
        float steering = 0.0f;         // Share of the vehicle's steering angle: 1 = front wheels, -0.3 = rear
        bool driven = false;           // The engine moves it
        bool handbrake = false;        // The handbrake locks it
        // Sideways and forward force it stands, in times its load. The game can change it at any time: 0.6
        // on grass, 0.15 on ice. Bodies with less friction than the default (0.5) also take from it.
        float grip = 1.2f;

        // --- State, written by the step ---
        bool grounded = false;
        Entity ground = kNullEntity; // What it is on; kNullEntity = voxels, or nothing
        glm::vec3 contactPoint{0.0f};
        glm::vec3 contactNormal{0.0f, 1.0f, 0.0f};
        float length = 0.3f;       // Of the spring: from 0 to suspensionLength
        float steerAngle = 0.0f;   // Radians, right is positive
        float spin = 0.0f;         // rad/s, forward is positive
        float spinAngle = 0.0f;    // Radians, to draw it
        float load = 0.0f;         // N with which it presses the ground
        glm::vec2 tireForce{0.0f}; // N on the vehicle: to the right, and forward
        float skid = 0.0f;         // m/s at which the tire slides beyond its grip: marks, smoke, sound
    };

    // ECS component (#511), next to a RigidBody that rotates and its Transform: PhysicsWorld::step drives it.
    // Accelerations are for the whole vehicle, so they are the same with any mass.
    struct Vehicle {
        std::vector<VehicleWheel> wheels;

        // --- Input, written by the game every step ---
        float throttle = 0.0f;  // -1..1. Against the movement it brakes first, then drives the other way
        float brake = 0.0f;     // 0..1
        float steer = 0.0f;     // -1..1, right is positive
        float handbrake = 0.0f; // 0..1

        // --- Engine and brakes ---
        float acceleration = 12.0f;  // m/s² from standstill; less and less up to the top speed
        float topSpeed = 45.0f;      // m/s
        float reverseSpeed = 12.0f;  // m/s
        float braking = 22.0f;       // m/s²
        float coasting = 1.0f;       // m/s² that it loses without throttle
        bool tractionControl = true; // The engine doesn't make the wheels slide
        bool antiLock = true;        // Neither do the brakes, so it can be steered meanwhile
        bool autoHold = true;        // Without throttle, it brakes when it's almost stopped

        // --- Steering ---
        float maxSteer = 0.6f;   // Radians
        float steerSpeed = 3.0f; // Radians per second
        bool steerAssist = true; // At speed, turns the wheels no more than the grip can use

        // --- Suspension: springs for the weight that each wheel carries at rest ---
        float suspensionFrequency = 2.5f; // Hz: 1.5 is soft, 4 hard. With more gravity it has to be higher
        float suspensionDamping = 0.6f;   // 1 = doesn't bounce

        // --- Tires ---
        float peakSlip = 0.14f; // Tangent of the angle at which a tire gives the most: more = lazier
        float slideGrip = 0.8f; // Share of the grip left when it slides: less = drifts more
        // Share of the push of the tires that acts at the height of the center of the body and not at the
        // ground: 0 = as in reality, it leans and may tip over; 1 = it never does
        float stability = 0.5f;
        float downforce = 0.0f; // Extra weight at top speed, in times its own

        // --- State, written by the step ---
        float speed = 0.0f; // m/s forward
        int groundedWheels = 0;

        // Four wheels: `track` between left and right, `wheelbase` between front and rear, attached at
        // `height` over the center of the body. Order: front left, front right, rear left, rear right. The
        // front ones steer. The rear ones have the handbrake, and some more grip, so that it goes straight on
        // rather than spinning around when it goes too fast in a curve: give them less for drifts.
        enum class Drive {
            Rear,
            Front,
            All
        };
        static Vehicle car(float track, float wheelbase, float height, float wheelRadius,
                           Drive drive = Drive::Rear);
    };

    // Where wheel `index` is in the world, for a body at `position` with `rotation` (interpolated or not).
    // The wheel turns around its local x axis.
    struct WheelPose {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };
    WheelPose wheelPose(const Vehicle& vehicle, std::size_t index, const glm::vec3& position,
                        const glm::quat& rotation);

} // namespace mge
