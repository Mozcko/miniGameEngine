#pragma once

#include <mge/core/math/Geometry.h>
#include <mge/core/physics/JointDesc.h>
#include <mge/procgen/MeshData.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

// Full rigid-body dynamics (#222, ADR 0010): an engine-facing wrapper over Jolt Physics. Bodies rotate
// (inertia from the shape), collide with contact manifolds and friction, sleep, and are linked by joints
// (fixed, hinge with motor, slider, ball, cone, distance / spring) that can break. Jolt types never appear in
// this header; positions are metres, y up, rotations are quaternions. Deterministic by default: the same
// steps from the same state give the same results on every platform (Jolt's cross-platform deterministic
// build, one thread).
//
//     mge::JoltWorld physics;
//     auto ground = physics.addBody(mge::BodyDesc::box({20, 1, 20}, mge::MotionType::Static), {0, -0.5f, 0});
//     auto crate  = physics.addBody(mge::BodyDesc::box({1, 1, 1}), {0, 5, 0});
//     physics.step(1.0f / 60.0f);
//     glm::vec3 p = physics.position(crate);
//
// ECS integration: JoltBody component + addJoltSystem (JoltBody.h). Ragdolls from a skeleton: Ragdoll.h.
namespace mge {

    enum class MotionType : std::uint8_t {
        Static,    // Never moves (level geometry)
        Kinematic, // Moved by the game (setTransform / moveKinematic), pushes dynamic bodies
        Dynamic    // Simulated
    };

    enum class ShapeType : std::uint8_t {
        Box,
        Sphere,
        Capsule,    // Along local y: radius + halfHeight of the cylinder part
        Cylinder,   // Along local y
        ConvexHull, // Of mesh->positions (dynamic meshes)
        Mesh        // Triangle mesh (static / kinematic only)
    };

    struct BodyDesc {
        ShapeType shape = ShapeType::Box;
        glm::vec3 halfExtents{0.5f};    // Box
        float radius = 0.5f;            // Sphere, capsule, cylinder
        float halfHeight = 0.5f;        // Capsule, cylinder
        const MeshData* mesh = nullptr; // ConvexHull / Mesh (copied when the body is created)
        MotionType motion = MotionType::Dynamic;
        float mass = 0.0f; // kg; 0 = from the shape's volume × 1000 kg/m³ (water)
        float friction = 0.5f;
        float restitution = 0.0f;
        float linearDamping = 0.05f;
        float angularDamping = 0.05f;
        float gravityFactor = 1.0f;
        bool sensor = false; // Reports contacts but doesn't collide
        bool allowSleep = true;
        bool continuous = false;          // Linear cast against tunnelling (fast projectiles)
        std::uint32_t userData = 0;       // Free for the game (JoltBody stores the entity index here)
        std::uint32_t collisionGroup = 0; // Bodies sharing a non-zero group never collide (ragdoll parts)

        static BodyDesc box(const glm::vec3& size, MotionType motion = MotionType::Dynamic);
        static BodyDesc sphere(float radius, MotionType motion = MotionType::Dynamic);
        static BodyDesc capsule(float radius, float height,
                                MotionType motion = MotionType::Dynamic); // Total height
        static BodyDesc convexHull(const MeshData& mesh, MotionType motion = MotionType::Dynamic);
        static BodyDesc triangleMesh(const MeshData& mesh, MotionType motion = MotionType::Static);
    };

    struct BodyId {
        std::uint32_t value = 0xffffffffu;
        bool valid() const { return value != 0xffffffffu; }
        bool operator==(const BodyId& o) const { return value == o.value; }
        bool operator!=(const BodyId& o) const { return value != o.value; }
    };

    // JointId and the joint descriptions are in <mge/core/physics/JointDesc.h>, shared with PhysicsWorld. An
    // invalid `b` pins `a` to the world.

    struct JoltSettings {
        glm::vec3 gravity{0.0f, -9.81f, 0.0f};
        std::uint32_t maxBodies = 8192;
        std::uint32_t maxBodyPairs = 16384;
        std::uint32_t maxContactConstraints = 8192;
        int collisionSteps = 1; // Sub-steps per step (raise for fast or heavy stacks)
        int threads = 0; // 0 = single-threaded and deterministic; > 0 = worker threads (not deterministic)
    };

    struct PhysicsRayHit {
        BodyId body;
        float distance = 0.0f;
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
    };

    struct ContactEvent {
        BodyId a, b;
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f}; // From a to b
        float impulse = 0.0f;   // Approximate, for sounds and damage
    };

    class JoltWorld {
    public:
        explicit JoltWorld(const JoltSettings& settings = {});
        ~JoltWorld();
        JoltWorld(const JoltWorld&) = delete;
        JoltWorld& operator=(const JoltWorld&) = delete;

        // --- Bodies ---
        BodyId addBody(const BodyDesc& desc, const glm::vec3& position,
                       const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        void removeBody(BodyId body);
        bool contains(BodyId body) const;
        std::size_t bodyCount() const;

        glm::vec3 position(BodyId body) const; // Centre of the shape
        glm::quat rotation(BodyId body) const;
        glm::vec3 linearVelocity(BodyId body) const;
        glm::vec3 angularVelocity(BodyId body) const; // rad/s, world space
        float mass(BodyId body) const;                // 0 for static / kinematic
        bool sleeping(BodyId body) const;
        std::uint32_t userData(BodyId body) const;

        void setTransform(BodyId body, const glm::vec3& position, const glm::quat& rotation); // Teleport
        // Kinematic bodies: reach this pose by the end of the next step (velocities set so contacts work)
        void moveKinematic(BodyId body, const glm::vec3& position, const glm::quat& rotation, float dt);
        void setLinearVelocity(BodyId body, const glm::vec3& velocity);
        void setAngularVelocity(BodyId body, const glm::vec3& velocity);
        void addForce(BodyId body, const glm::vec3& force); // Until the next step
        void addTorque(BodyId body, const glm::vec3& torque);
        void addImpulse(BodyId body, const glm::vec3& impulse);
        void addImpulseAt(BodyId body, const glm::vec3& impulse, const glm::vec3& point);
        void wake(BodyId body);

        // --- Joints ---
        JointId addFixedJoint(BodyId a, BodyId b, const FixedJointDesc& desc = {});
        JointId addHingeJoint(BodyId a, BodyId b, const HingeJointDesc& desc);
        JointId addSliderJoint(BodyId a, BodyId b, const SliderJointDesc& desc);
        JointId addBallJoint(BodyId a, BodyId b, const BallJointDesc& desc);
        JointId addConeJoint(BodyId a, BodyId b, const ConeJointDesc& desc);
        JointId addDistanceJoint(BodyId a, BodyId b, const DistanceJointDesc& desc);
        void removeJoint(JointId joint);
        bool contains(JointId joint) const;
        std::size_t jointCount() const;
        // Hinge / slider motors: speed in rad/s or m/s
        void setMotor(JointId joint, bool enabled, float speed);
        float hingeAngle(JointId joint) const;     // Radians, 0 at creation
        float sliderPosition(JointId joint) const; // Metres, 0 at creation
        // Joints that broke during the last step (already removed)
        const std::vector<JointId>& brokenJoints() const { return m_broken; }

        // --- Simulation ---
        void step(float dt);
        void setGravity(const glm::vec3& gravity);
        const std::vector<ContactEvent>& contacts() const; // Contacts that started during the last step
        std::optional<PhysicsRayHit> raycast(const Ray& ray, float maxDistance) const;
        // Bodies whose shape overlaps the sphere
        std::vector<BodyId> overlapSphere(const glm::vec3& center, float radius) const;

        // Total kinetic + potential energy of the dynamic bodies (tests, debugging)
        float energy() const;

        // Bodies created for ECS entities (key: entity index << 32 | generation), kept by syncJoltBodies
        std::map<std::uint64_t, BodyId>& entityBodies() { return m_entityBodies; }

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
        std::vector<JointId> m_broken;
        std::map<std::uint64_t, BodyId> m_entityBodies;
    };

} // namespace mge
