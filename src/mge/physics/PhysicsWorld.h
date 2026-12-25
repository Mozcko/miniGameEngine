#pragma once

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SpatialHash.h>

#include <glm/glm.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace mge {

    struct PhysicsSettings {
        glm::vec3 gravity{0.0f, -28.0f, 0.0f}; // Same as character controller
        int solverIterations = 4;              // Bodies that don't rotate
        int substeps = 4;                      // Bodies that rotate: more for taller stacks and faster spins
        float positionCorrection = 0.8f;       // Fraction of penetration corrected per step (Baumgarte)
        float penetrationSlop = 0.005f;
        // Rotating bodies that for sleepDelay (s) don't go anywhere faster than sleepVelocity (m/s) fall
        // asleep. 0 = never.
        float sleepVelocity = 0.05f;
        float sleepDelay = 0.5f;
        float cellSize = 2.0f; // For SpatialHash
    };

    class RotatingBodies;

    class PhysicsWorld {
    public:
        // Empty voxels = no voxel world
        explicit PhysicsWorld(PhysicsSettings initialSettings = {}, SolidQuery initialVoxels = {});
        ~PhysicsWorld();
        PhysicsWorld(const PhysicsWorld& other);
        PhysicsWorld& operator=(const PhysicsWorld& other);
        PhysicsWorld(PhysicsWorld&& other) noexcept;
        PhysicsWorld& operator=(PhysicsWorld&& other) noexcept;

        // One fixed step over all <RigidBody, Transform> entities in the registry. `jobs` shares out part of
        // the work, with the same result (#497). Bodies that rotate, and what touches them, go through
        // RotatingBodies first. A world without them does exactly what it did before they existed (#507).
        void step(Registry& registry, float dt, JobSystem* jobs = nullptr);

        PhysicsSettings& settings() { return m_settings; }
        const PhysicsSettings& settings() const { return m_settings; }

        void setVoxels(SolidQuery voxels) { m_voxels = std::move(voxels); }
        const SolidQuery& voxels() const { return m_voxels; }

        // Broadphase pairs from the last step (for the performance overlay)
        std::size_t lastPairCount() const { return m_lastPairCount; }

        // Rotating bodies that are at rest, after the last step
        std::size_t sleepingCount() const;

    private:
        friend class RotatingBodies;
        friend class SleepingBodies;

        struct BodyEntry {
            Entity entity;
            RigidBody* body = nullptr;
            Transform* transform = nullptr;
            glm::vec3 motion{0.0f}; // Of this step, if it is solved
            bool solved = false;    // Touches a body that rotates: velocity and motion are up to date
            bool supported = false; // Rests on one, or is one that rests on something
            bool asleep = false;    // If also solved, it holds up something that is awake
            bool moved = false;     // By the game, since the last step
        };

        struct SolverContact {
            std::uint32_t idxA = 0;
            std::uint32_t idxB = 0;
            glm::vec3 normal{0.0f, 1.0f, 0.0f};
            float effInvA = 0.0f;
            float effInvB = 0.0f;
            float effSum = 0.0f;
            float velocityBias = 0.0f;
            float mu = 0.0f;
            float minNormalImpulse = 0.0f;
            float normalImpulse = 0.0f;
            glm::vec3 tangentImpulse{0.0f};
        };

        PhysicsSettings m_settings;
        SolidQuery m_voxels;
        std::size_t m_lastPairCount = 0;
        SpatialHash m_spatialHash;

        // Member buffers to avoid memory allocations per step
        std::vector<BodyEntry> m_bodies;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_pairs;
        std::vector<SolverContact> m_contacts;
        std::unique_ptr<RotatingBodies> m_rotating; // Made when the first one appears
    };

    // Registers the system in SystemPhase::Fixed; physics must outlive the World
    void addPhysicsSystem(World& world, PhysicsWorld& physics);

} // namespace mge
