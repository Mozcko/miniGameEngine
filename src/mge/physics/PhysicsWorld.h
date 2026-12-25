#pragma once

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/physics/JointDesc.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SpatialHash.h>

#include <glm/glm.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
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
        glm::vec3 wind{0.0f};  // m/s, for ropes and cloths. Change it over time for gusts.
        int softSubsteps = 8;  // Ropes and cloths: more for a heavy cloth that hangs from few pins
    };

    struct BodyRaycastHit {
        Entity entity = kNullEntity; // kNullEntity = the voxel world
        float distance = 0.0f;       // 0 if the ray starts inside
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
    };

    class Joints;
    class RotatingBodies;
    class SoftBodies;
    class Vehicles;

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
        // Bodies with a Vehicle component drive (#511). SoftBody components, ropes and cloths, move last
        // (#512).
        void step(Registry& registry, float dt, JobSystem* jobs = nullptr);

        PhysicsSettings& settings() { return m_settings; }
        const PhysicsSettings& settings() const { return m_settings; }

        void setVoxels(SolidQuery voxels) { m_voxels = std::move(voxels); }
        const SolidQuery& voxels() const { return m_voxels; }

        // Broadphase pairs from the last step (for the performance overlay)
        std::size_t lastPairCount() const { return m_lastPairCount; }

        // Rotating bodies that are at rest, after the last step
        std::size_t sleepingCount() const;

        // The first body, or voxel, that the ray meets. `ignore` is usually the one that casts it. Tries
        // every body: for many rays per frame use CollisionWorld.
        std::optional<BodyRaycastHit> raycast(Registry& registry, const Ray& ray, float maxDistance,
                                              Entity ignore = kNullEntity) const;

        // Joints (#509), as those of JoltWorld. They hold two bodies together where they are now, or one to
        // the world if `b` is kNullEntity: put the bodies in place first. Invalid if one isn't a body. The
        // bodies may be of either kind, but those that don't rotate only follow. A joint goes away with its
        // bodies, and isn't saved in scenes.
        JointId addFixedJoint(Registry& registry, Entity a, Entity b, const FixedJointDesc& desc = {});
        JointId addHingeJoint(Registry& registry, Entity a, Entity b, const HingeJointDesc& desc);
        JointId addSliderJoint(Registry& registry, Entity a, Entity b, const SliderJointDesc& desc);
        JointId addBallJoint(Registry& registry, Entity a, Entity b, const BallJointDesc& desc);
        JointId addConeJoint(Registry& registry, Entity a, Entity b, const ConeJointDesc& desc);
        JointId addDistanceJoint(Registry& registry, Entity a, Entity b, const DistanceJointDesc& desc);
        void removeJoint(JointId joint);
        bool contains(JointId joint) const;
        std::size_t jointCount() const;
        // Hinge / slider motors: speed in rad/s or m/s
        void setMotor(JointId joint, bool enabled, float speed);
        float hingeAngle(JointId joint) const;     // Radians, 0 at creation, after the last step
        float sliderPosition(JointId joint) const; // Metres, 0 at creation, after the last step
        // Joints that broke during the last step (already removed)
        const std::vector<JointId>& brokenJoints() const;

        // Floating origin: call it along with rebasePhysics, for the joints that hold a body to the world
        void shiftOrigin(const glm::vec3& shift);

    private:
        friend class Joints;
        friend class RotatingBodies;
        friend class SleepingBodies;
        friend class SoftBodies;
        friend class Vehicles;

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

        void stepBodies(Registry& registry, float dt, JobSystem* jobs);
        Joints& joints();

        PhysicsSettings m_settings;
        SolidQuery m_voxels;
        std::size_t m_lastPairCount = 0;
        SpatialHash m_spatialHash;

        // Member buffers to avoid memory allocations per step
        std::vector<BodyEntry> m_bodies;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_pairs;
        std::vector<SolverContact> m_contacts;
        std::unique_ptr<RotatingBodies> m_rotating; // Made when the first one appears
        std::unique_ptr<Joints> m_joints;           // As well
        std::unique_ptr<Vehicles> m_vehicles;       // As well
        std::unique_ptr<SoftBodies> m_softBodies;   // As well
    };

    // Registers the system in SystemPhase::Fixed; physics must outlive the World
    void addPhysicsSystem(World& world, PhysicsWorld& physics);

} // namespace mge
