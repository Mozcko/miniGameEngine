#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/Narrowphase.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SleepingBodies.h>
#include <mge/physics/SpatialHash.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace mge {

    // The part of PhysicsWorld::step for bodies that rotate and everything they touch (#507, ADR 0015).
    // Internal to mge_physics: not installed.
    //
    // Sequential impulses with warm starting, in small steps: the contacts are found once per step, and then
    // each substep integrates, solves and moves. Contacts push out like stiff damped springs, and shapes that
    // are about to touch have a contact already, which only stops what would go through.
    class RotatingBodies {
    public:
        // `bodies` come sorted by entity. Moves the oriented ones. The others that touch them only get their
        // new velocity and motion (BodyEntry::solved): the caller moves those.
        void step(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                  const SolidQuery& voxels, float dt);

        std::size_t pairCount() const { return m_pairs.size(); }
        std::size_t sleepingCount() const { return m_sleeping.size(); }

    private:
        static constexpr std::uint32_t kVoxels = 0xFFFFFFFFu; // As the second body of a pair

        // A body during the substeps
        struct Moving {
            glm::vec3 velocity{0.0f};
            glm::vec3 angularVelocity{0.0f};
            glm::vec3 moved{0.0f}; // Since the start of the step
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
            glm::quat turned{1.0f, 0.0f, 0.0f, 0.0f}; // Since the start of the step
            glm::mat3 drift{0.0f};                    // turned as a matrix, minus the identity
            glm::mat3 inverseInertia{0.0f};
            glm::vec3 inertia{0.0f}; // Around its own axes
            glm::vec3 acceleration{0.0f};
            float inverseMass = 0.0f;
            float linearDamping = 0.0f;
            float angularDamping = 0.0f;
            float coreRadius = 0.0f; // Sphere around the center that never enters the ground
            bool turns = false;
            bool gyroscopic = false;
            bool nearVoxels = false;
            bool onGround = false; // Doesn't rotate, and rests on something that doesn't either
        };

        // A direction in which a contact pushes, with what a unit impulse does to the bodies
        struct Row {
            glm::vec3 axis{0.0f};
            glm::vec3 turnA{0.0f}; // Offset × axis
            glm::vec3 turnB{0.0f};
            glm::vec3 spinA{0.0f}; // Change of the angular velocity
            glm::vec3 spinB{0.0f};
            float mass = 0.0f; // Impulse that changes the relative velocity by 1
            float impulse = 0.0f;
        };

        struct Softness {
            float biasRate = 0.0f;
            float massScale = 1.0f;
            float impulseScale = 0.0f;
        };

        struct Contact {
            std::uint32_t a = 0; // Indices into m_moving. The last one is the world, which doesn't move.
            std::uint32_t b = 0;
            Row normal; // From A towards B
            Row tangent;
            Row bitangent;
            glm::vec3 offsetA{0.0f}; // From the center of A, at the start of the step
            glm::vec3 offsetB{0.0f};
            float separation = 0.0f; // Without what the offsets already say
            float inverseMassA = 0.0f;
            float inverseMassB = 0.0f;
            float friction = 0.0f;
            float restitution = 0.0f;
            float approach = 0.0f; // Normal velocity at the start of the step
            float peakImpulse = 0.0f;
            Softness soft;
            bool fixedSide = false; // One of the two can't move
        };

        // A contact of the last step, to start from its impulses
        struct Remembered {
            Entity a;
            Entity b;
            glm::vec3 localA{0.0f}; // In the space of each body
            glm::vec3 localB{0.0f};
            glm::vec3 normal{0.0f};
            glm::vec3 friction{0.0f}; // Impulse, in world space
            float normalImpulse = 0.0f;
            std::uint32_t island = 0; // Of the bodies, if they sleep
        };

        static Softness softness(float frequency, float damping, float h);

        // While looking for the bodies that can sleep: one per body, and those of an island share the root's
        struct Island {
            std::uint32_t parent = 0; // Another body of the island, or this one if it is the root
            std::uint32_t id = 0;     // If it sleeps
            bool member = false;      // Rotates and isn't static: the rest only hold islands up
            bool touching = false;
            bool restless = false;
            bool supported = false;
        };

        void solveAll(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                      const SolidQuery& voxels, float dt);
        // Wakes what awake bodies touch, except when a body that doesn't rotate just rests on it
        void touchSleeping(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                           float dt);
        void recallWoken();
        void fallAsleep(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                        const SolidQuery& voxels, float dt);
        std::uint32_t rootOf(std::uint32_t body);
        // Fills m_points
        void collide(const PhysicsWorld::BodyEntry& a, const PhysicsWorld::BodyEntry& b, float dt);
        void findPairs(const std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                       const SolidQuery& voxels, float dt);
        void prepareBodies(const std::vector<PhysicsWorld::BodyEntry>& bodies,
                           const PhysicsSettings& settings);
        void findContacts(std::vector<PhysicsWorld::BodyEntry>& bodies, const SolidQuery& voxels, float dt);
        void addContacts(const std::vector<PhysicsWorld::BodyEntry>& bodies, std::uint32_t a,
                         std::uint32_t b);
        void prepareContacts(float h);
        void recall(std::size_t firstContact, Entity a, Entity b);
        void integrateVelocities(float h);
        void integratePositions(float h);
        void warmStart();
        void solve(float h, bool pushOut);
        void bounce();
        void remember(const std::vector<PhysicsWorld::BodyEntry>& bodies);
        void stopAtFixed(const std::vector<PhysicsWorld::BodyEntry>& bodies);
        void finish(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                    const SolidQuery& voxels, float dt);
        void apply(const Contact& contact, const Row& row, float impulse);
        float relativeVelocity(const Contact& contact, const Row& row) const;

        SpatialHash m_hash{2.0f};
        std::vector<Aabb> m_bounds;
        std::vector<std::uint32_t> m_large; // Bodies that would fill too many cells of the hash
        std::vector<std::uint32_t> m_found;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_pairs;
        std::vector<Moving> m_moving;
        std::vector<ContactPoint> m_points;
        std::vector<Contact> m_contacts;
        std::vector<Remembered> m_remembered;
        std::vector<Remembered> m_newlyRemembered;
        std::size_t m_nextRemembered = 0;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_nearFixed; // Body, body that can't move
        NarrowphaseScratch m_scratch;

        SleepingBodies m_sleeping;
        std::vector<PhysicsWorld::BodyEntry> m_awake; // And those that hold them up
        std::vector<std::uint32_t> m_awakeIndices;
        std::vector<Island> m_islands; // The last one is the world
        std::vector<Remembered> m_asleepContacts;
    };

} // namespace mge
