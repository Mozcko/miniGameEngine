#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Registry.h>
#include <mge/physics/PhysicsWorld2D.h>
#include <mge/physics/SolverBody.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace mge {

    // Internal to mge_physics: not installed.

    inline float cross2D(const glm::vec2& a, const glm::vec2& b) {
        return a.x * b.y - a.y * b.x;
    }
    // Velocity of a point at `offset` from the center of what turns at 1 rad/s
    inline glm::vec2 spin2D(const glm::vec2& offset) {
        return {-offset.y, offset.x};
    }
    inline glm::vec2 rotated2D(const glm::vec2& v, float angle) {
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        return {c * v.x - s * v.y, s * v.x + c * v.y};
    }
    // The same angle, between -pi and pi
    inline float wrapped2D(float angle) {
        return angle - 6.28318531f * std::floor(angle / 6.28318531f + 0.5f);
    }

    // A body during the substeps
    struct SolverBody2D {
        glm::vec2 velocity{0.0f};
        float spin = 0.0f;
        float inverseMass = 0.0f;
        float inverseInertia = 0.0f;
        glm::vec2 moved{0.0f}; // Since the start of the step
        float turned = 0.0f;
        float sine = 0.0f; // Of `turned`
        float drop = 0.0f; // Its cosine, minus 1
        glm::vec2 acceleration{0.0f};
        float linearDamping = 0.0f;
        float angularDamping = 0.0f;

        // What turning did to an offset from the center
        glm::vec2 drift(const glm::vec2& offset) const {
            return {drop * offset.x - sine * offset.y, sine * offset.x + drop * offset.y};
        }
    };

    // The joints of a PhysicsWorld2D (#510), solved as those in 3D (see Joints.h)
    class Joints2D {
    public:
        JointId add(Registry& registry, Entity a, Entity b, const RevoluteJoint2DDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const DistanceJoint2DDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const WeldJoint2DDesc& desc);
        void remove(JointId id);
        void setMotor(JointId id, bool enabled, float speed);

        bool contains(JointId id) const { return find(id) != nullptr; }
        std::size_t size() const { return m_joints.size(); }
        float angle(JointId id) const;
        const std::vector<JointId>& broken() const { return m_broken; }

        // Where a body is at the start of the step
        struct Frame {
            Entity entity;
            glm::vec2 position{0.0f}; // Of its Transform
            glm::vec2 center{0.0f};   // Of mass
            float angle = 0.0f;
        };

        // First thing in a step. `frames` come sorted by entity. Drops the joints of the bodies that are
        // gone, and leaves in `disturbed` the indices of those whose joints changed.
        void begin(const std::vector<Frame>& frames, std::vector<std::uint32_t>& disturbed);
        // Pairs of indices, the lower first, that don't collide. Sorted.
        const std::vector<std::pair<std::uint32_t, std::uint32_t>>& separated() const { return m_separated; }

        struct Link {
            std::uint32_t a = 0; // The index after the last body is the world
            std::uint32_t b = 0;
            bool turning = false;    // Its motor isn't stopped by anything
            std::uint32_t joint = 0; // Index in m_joints
            glm::vec2 offsetA{0.0f}; // From the center of each body to where it is held, at the start
            glm::vec2 offsetB{0.0f};
            glm::vec2 between{0.0f}; // From the center of B to that of A
            float angle = 0.0f;
        };
        const std::vector<Link>& links() const { return m_links; }

        // The substeps. Joints between bodies that don't move are left out.
        void prepare(const std::vector<Frame>& frames, const std::vector<SolverBody2D>& moving, float h);
        void warmStart(std::vector<SolverBody2D>& moving);
        void solve(std::vector<SolverBody2D>& moving, bool pushOut);
        void measure();
        void finish(const std::vector<SolverBody2D>& moving, int substeps);

    private:
        enum class Kind : std::uint8_t {
            Revolute,
            Distance,
            Weld
        };
        struct Joint {
            std::uint32_t id = 0;
            Kind kind = Kind::Revolute;
            bool collideConnected = false;
            bool motor = false;
            bool limited = false;
            Entity a;
            Entity b;                // kNullEntity: the world
            glm::vec2 anchorA{0.0f}; // From the Transform of each body, in its own space
            glm::vec2 anchorB{0.0f};
            float reference = 0.0f; // Angle between them at creation
            float low = 0.0f;       // Limits: angle or distance
            float high = 0.0f;
            float motorSpeed = 0.0f;
            float maxMotor = 0.0f;
            float frequency = 0.0f;
            float damping = 0.0f;
            float breakForce = 0.0f;

            // Impulses, kept from step to step to start from them
            glm::vec2 linear{0.0f}; // x is the one of a rod
            float angular = 0.0f;
            float motorImpulse = 0.0f;
            float lowImpulse = 0.0f;
            float highImpulse = 0.0f;

            bool atLimit = false;
            float position = 0.0f;
            float pull = 0.0f;
        };
        struct Row {
            glm::vec2 axis{0.0f};
            float turnA = 0.0f;
            float turnB = 0.0f;
        };
        struct Placed {
            glm::vec2 offsetA{0.0f};
            glm::vec2 offsetB{0.0f};
            glm::vec2 apart{0.0f}; // From where B is held to where A is
            float angle = 0.0f;
        };

        const Joint* find(JointId id) const;
        Joint* find(JointId id);
        JointId make(Registry& registry, Joint joint, const JointCommon& desc, const glm::vec2& anchorA,
                     const glm::vec2& anchorB);
        static Placed placed(const Link& link, const SolverBody2D& a, const SolverBody2D& b);
        static Row distanceRow(const Placed& at);
        static glm::mat2 pointInverseMass(const Placed& at, const SolverBody2D& a, const SolverBody2D& b);
        static float speed(const Row& row, const SolverBody2D& a, const SolverBody2D& b);
        static float inverseMass(const Row& row, const SolverBody2D& a, const SolverBody2D& b);
        static void push(const Row& row, float impulse, SolverBody2D& a, SolverBody2D& b);
        void solveLimit(float& impulse, const Row& row, float towards, float room, const Softness& soft,
                        SolverBody2D& a, SolverBody2D& b, bool pushOut) const;
        void solveRevolute(Joint& joint, const Placed& at, const Softness& soft, SolverBody2D& a,
                           SolverBody2D& b, bool pushOut) const;
        void solveDistance(Joint& joint, const Placed& at, const Softness& soft, SolverBody2D& a,
                           SolverBody2D& b, bool pushOut) const;
        static void solveWeld(Joint& joint, const Placed& at, const Softness& soft, SolverBody2D& a,
                              SolverBody2D& b);

        std::vector<Joint> m_joints; // By id
        std::uint32_t m_lastId = 0;
        std::vector<Entity> m_disturbed;
        std::vector<JointId> m_broken;
        std::vector<Link> m_links;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_separated;
        float m_h = 0.0f;
    };

} // namespace mge
