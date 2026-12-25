#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/physics/JointDesc.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/SolverBody.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace mge {

    // The joints of a PhysicsWorld (#509). Internal to mge_physics: not installed.
    //
    // Solved with the contacts, in the substeps of RotatingBodies and before them, so that a joint gives way
    // rather than push a body through the ground. Every joint keeps, on each of its bodies, where it is held
    // and which way it points; what it corrects is how far those two have come apart.
    class Joints {
    public:
        JointId add(Registry& registry, Entity a, Entity b, const FixedJointDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const HingeJointDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const SliderJointDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const BallJointDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const ConeJointDesc& desc);
        JointId add(Registry& registry, Entity a, Entity b, const DistanceJointDesc& desc);
        void remove(JointId id);
        void setMotor(JointId id, bool enabled, float speed);
        void shiftOrigin(const glm::vec3& shift);

        bool contains(JointId id) const { return find(id) != nullptr; }
        std::size_t size() const { return m_joints.size(); }
        float hingeAngle(JointId id) const;
        float sliderPosition(JointId id) const;
        const std::vector<JointId>& broken() const { return m_broken; }

        // First thing in a step, with all the bodies: drops the joints of those that are gone and wakes those
        // whose joints changed
        void begin(std::vector<PhysicsWorld::BodyEntry>& bodies);
        // Takes out the pairs that a joint keeps from colliding. Both have indices of `bodies`, the lower
        // first.
        void separate(const std::vector<PhysicsWorld::BodyEntry>& bodies,
                      std::vector<std::pair<std::uint32_t, std::uint32_t>>& pairs);

        // Bodies that take part, by index. The one after the last is the world.
        struct Link {
            std::uint32_t a = 0;
            std::uint32_t b = 0;
            bool turning = false; // Its motor isn't stopped by anything
        };
        const std::vector<Link>& links() const { return m_links; }

        // The substeps. `bodies` may leave out sleeping ones; `moving` has one more, for the world.
        void prepare(std::vector<PhysicsWorld::BodyEntry>& bodies, const std::vector<SolverBody>& moving,
                     float h);
        void warmStart(std::vector<SolverBody>& moving);
        void solve(std::vector<SolverBody>& moving, bool pushOut);
        void measure(); // At the end of each substep: how hard the joints pull
        void finish(const std::vector<SolverBody>& moving, int substeps);

    private:
        enum class Kind : std::uint8_t {
            Fixed,
            Hinge,
            Slider,
            Ball,
            Cone,
            Distance
        };

        struct Joint {
            std::uint32_t id = 0;
            Kind kind = Kind::Fixed;
            bool collideConnected = false;
            bool motor = false;
            bool limited = false;
            bool leansOnOther = false; // A hinge of a pair with another point held on its axis
            Entity a;
            Entity b; // kNullEntity: the world
            glm::vec3 anchorA{
                0.0f}; // From the center of each body, in its own space. For the world, a place.
            glm::vec3 anchorB{0.0f};
            glm::quat axesA{1.0f, 0.0f, 0.0f, 0.0f}; // The joint's axis is z. The same for both at creation.
            glm::quat axesB{1.0f, 0.0f, 0.0f, 0.0f};
            float low = 0.0f; // Limits: angle, distance, or twist of a cone
            float high = 0.0f;
            float cone = 0.0f;
            float motorSpeed = 0.0f;
            float maxMotor = 0.0f; // Force or torque
            float frequency = 0.0f;
            float damping = 0.0f;
            float breakForce = 0.0f;

            // Impulses, kept from step to step to start from them
            glm::vec3 linear{0.0f};  // In world space, or along the axes of B for a slider
            glm::vec3 angular{0.0f}; // In world space, or around the axes of B for a hinge
            float motorImpulse = 0.0f;
            float lowImpulse = 0.0f;
            float highImpulse = 0.0f;
            float swingImpulse = 0.0f;

            bool atLimit = false;  // The one that the motor turns towards
            float position = 0.0f; // Hinge angle or slider position
            float pull = 0.0f;     // Impulse of each substep, added up
            std::uint32_t indexA = 0;
            std::uint32_t indexB = 0;
        };

        // One direction in which a joint pushes: along a line, around one, or both
        struct Row {
            glm::vec3 axis{0.0f};
            glm::vec3 turnA{0.0f};
            glm::vec3 turnB{0.0f};
        };

        // Where a joint is now
        struct Placed {
            glm::vec3 offsetA{0.0f}; // From the center of each body to where it is held
            glm::vec3 offsetB{0.0f};
            glm::vec3 apart{0.0f};                      // From where B is held to where A is
            glm::mat3 axes{1.0f};                       // Of B
            glm::quat relative{1.0f, 0.0f, 0.0f, 0.0f}; // Of the axes of A, as seen from those of B
        };

        const Joint* find(JointId id) const;
        Joint* find(JointId id);
        // Fills in what all the joints have in common. Null if there can't be one.
        Joint* make(Registry& registry, Entity a, Entity b, const JointCommon& desc, Kind kind);
        // `anchorA` and `anchorB` in world space, `axis` for z
        JointId place(Registry& registry, Joint& joint, const glm::vec3& anchorA, const glm::vec3& anchorB,
                      const glm::vec3& axis);

        // Two hinges of a door hold its turn twice, at their points and with their axes. Such redundant
        // pushes fight each other and grow, so then the points do it alone.
        void findRedundant();

        Placed placed(const Joint& joint, const SolverBody& a, const SolverBody& b, std::size_t link) const;
        static Row slideRow(const Placed& at, const glm::vec3& axis);
        static Row turnRow(const glm::vec3& axis) { return {glm::vec3(0.0f), axis, axis}; }
        static Row twistRow(const Placed& at);
        static Row distanceRow(const Placed& at);
        static Row swingRow(const Placed& at);
        static float twist(const glm::quat& relative);

        static float speed(const Row& row, const SolverBody& a, const SolverBody& b);
        static float inverseMass(const Row& x, const Row& y, const SolverBody& a, const SolverBody& b);
        static void push(const Row& row, float impulse, SolverBody& a, SolverBody& b);
        static void pushPoint(const Placed& at, const glm::vec3& impulse, SolverBody& a, SolverBody& b);

        // The same push with the reaction of a point or of a turn that has to stay as it is, so that solving
        // one doesn't undo the other. `reaction` is the one to an impulse of 1.
        static Row holdingPoint(const Row& row, const Placed& at, const glm::mat3& pointMass,
                                const SolverBody& a, const SolverBody& b, glm::vec3& reaction);
        static Row holdingTurn(const Row& row, const glm::mat3& turnMass, const SolverBody& a,
                               const SolverBody& b, glm::vec3& reaction);

        // Motor and limits. Returns the change of the impulse along the row.
        float solveAxis(Joint& joint, const Row& row, float position, const Softness& soft, SolverBody& a,
                        SolverBody& b, bool pushOut) const;
        // Impulse of a limit: `room` is how far it is, and `towards` the direction in which it pushes along
        // row
        void solveLimit(float& impulse, const Row& row, float towards, float room, const Softness& soft,
                        SolverBody& a, SolverBody& b, bool pushOut) const;
        // Two rows at once that hold `error` at 0. Their impulses are x and y. Returns the change of both.
        static glm::vec2 solveTwo(glm::vec3& impulse, const Row& first, const Row& second,
                                  const glm::vec2& error, const Softness& soft, SolverBody& a, SolverBody& b);
        static void solveTurn(glm::vec3& impulse, const Placed& at, const glm::mat3& turnMass,
                              const Softness& soft, SolverBody& a, SolverBody& b);
        static void solvePoint(glm::vec3& impulse, const Placed& at, const glm::mat3& pointMass,
                               const Softness& soft, SolverBody& a, SolverBody& b);
        // The point of a fixed joint, which knows that the turn is held too
        static void solveWeld(Joint& joint, const Placed& at, const glm::mat3& turnMass, const Softness& soft,
                              SolverBody& a, SolverBody& b);
        void solveDistance(Joint& joint, const Placed& at, const Softness& soft, SolverBody& a, SolverBody& b,
                           bool pushOut) const;

        std::vector<Joint> m_joints; // By id
        std::uint32_t m_lastId = 0;
        bool m_changed = false; // Joints came or went since findRedundant
        std::vector<Entity> m_disturbed;
        std::vector<JointId> m_broken;

        // Of this step
        std::vector<Link> m_links;
        std::vector<std::uint32_t> m_active; // The joint of each link
        std::vector<glm::vec3> m_between;    // From the center of B to that of A, at its start
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_separated;
        float m_h = 0.0f;
    };

} // namespace mge
