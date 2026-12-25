#pragma once

#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/Vehicle.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace mge {

    // Internal: what drives the bodies with a Vehicle (#511). Once per step it looks for the ground under
    // each wheel, solves springs, tires, engine and brakes against the velocities that the vehicle would
    // have at the end of the step, and leaves the result as forces on the bodies for the solver.
    class Vehicles {
    public:
        void step(Registry& registry, std::vector<PhysicsWorld::BodyEntry>& bodies,
                  const PhysicsSettings& settings, const SolidQuery& voxels, float dt);

    private:
        static constexpr std::uint32_t kNoBody = 0xFFFFFFFFu;

        struct Driven {
            std::uint32_t body = 0;
            Vehicle* vehicle = nullptr;
        };

        // A wheel that touches the ground, during one step. Impulses are over the whole step.
        struct Contact {
            VehicleWheel* wheel = nullptr;
            std::uint32_t ground = kNoBody; // If it can move
            glm::vec3 normal{0.0f, 1.0f, 0.0f};
            glm::vec3 forward{0.0f, 0.0f, -1.0f};
            glm::vec3 right{1.0f, 0.0f, 0.0f};
            glm::vec3 offset{0.0f};     // From the center of the body to the ground
            glm::vec3 tireOffset{0.0f}; // To where the tire pushes
            glm::vec3 turnNormal{0.0f}; // Change of angular velocity per unit of impulse
            glm::vec3 turnForward{0.0f};
            glm::vec3 turnRight{0.0f};
            float responseNormal = 0.0f; // Change of velocity at the contact per unit of impulse
            float responseForward = 0.0f;
            float responseRight = 0.0f;
            float groundNormal = 0.0f, groundForward = 0.0f, groundRight = 0.0f; // Velocity of the ground
            float springImpulse = 0.0f;                                          // Of the spring as it is now
            float springDamping = 0.0f;                                          // Impulse per m/s
            float pushOut = 0.0f; // m/s at which it has to leave the ground, with the spring compressed
            // Change of the ground's velocity along the tire per unit of impulse, if it can move
            float responseGround = 0.0f;
            float grip = 0.0f;
            float spring = 0.0f, stop = 0.0f, along = 0.0f, across = 0.0f; // Impulses
        };

        // Engine and brakes of a wheel during one step, as changes of its angular momentum
        struct Axle {
            float inertia = 1.0f;
            float momentum = 0.0f; // Before engine, brakes and tire
            float engine = 0.0f;
            float brake = 0.0f;
            bool locks = false; // The handbrake has no ABS
            float spin = 0.0f;
            bool sliding = false; // In the step before
        };

        void drive(std::size_t index, std::vector<PhysicsWorld::BodyEntry>& bodies,
                   const PhysicsSettings& settings, const SolidQuery& voxels, float dt);
        void shareWeight(const Vehicle& vehicle, float mass);
        void steer(Vehicle& vehicle, const glm::vec3& localVelocity, float gravity, float dt) const;
        void findNear(std::size_t self, const Vehicle& vehicle,
                      const std::vector<PhysicsWorld::BodyEntry>& bodies);

        std::vector<Driven> m_vehicles;
        std::vector<Aabb> m_bounds; // Of every body
        std::vector<std::uint32_t> m_near;
        std::vector<float> m_weights; // Mass that each wheel carries at rest
        std::vector<Axle> m_axles;
        std::vector<Contact> m_contacts;
    };

} // namespace mge
