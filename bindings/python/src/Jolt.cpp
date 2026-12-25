// Jolt physics for Python (#383), mirroring the C API's mge_jolt_* functions. Optional: without
// MGE_PYTHON_HAS_JOLT the classes exist (same stub) but JoltWorld() raises.
// Not Common.h: mge_physics' mge::ShapeType clashes with Jolt's
#include "Base.h"

#include <mge/core/ecs/Registry.h>

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

#if MGE_PYTHON_HAS_JOLT
#include <mge/jolt/JoltBody.h>
#include <mge/jolt/JoltWorld.h>
#endif

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        enum class JoltShape {
            Box,
            Sphere,
            Capsule,
            Cylinder
        };
        enum class JoltMotion {
            Static,
            Kinematic,
            Dynamic
        };
        enum class JoltJoint {
            Fixed,
            Hinge,
            Slider,
            Ball,
            Distance
        };

        struct JoltBodySettings {
            JoltShape shape = JoltShape::Box;
            JoltMotion motion = JoltMotion::Dynamic;
            glm::vec3 halfExtents{0.5f};
            float radius = 0.5f;
            float halfHeight = 0.5f;
            float mass = 0.0f;
            float friction = 0.5f;
            float restitution = 0.0f;
            float linearDamping = 0.05f;
            float angularDamping = 0.05f;
            float gravityFactor = 1.0f;
            bool sensor = false;
            bool continuous = false;
            std::uint32_t userData = 0;
            std::uint32_t collisionGroup = 0;
        };

        struct JoltJointSettings {
            JoltJoint type = JoltJoint::Fixed;
            glm::vec3 anchor{0.0f};
            glm::vec3 axis{0.0f, 0.0f, 1.0f};
            glm::vec3 anchorB{0.0f};
            std::optional<float> minLimit, maxLimit; // Without a value: the default of the type
            bool motor = false;
            float motorSpeed = 0.0f;
            float maxMotorForce = 1e4f;
            float breakForce = 0.0f;
        };

        struct JoltRayHit {
            std::uint32_t body = 0;
            float distance = 0.0f;
            glm::vec3 point{0.0f};
            glm::vec3 normal{0.0f};
        };

#if MGE_PYTHON_HAS_JOLT
        constexpr bool kHasJolt = true;

        mge::BodyDesc toEngine(const JoltBodySettings& s) {
            mge::BodyDesc d;
            switch (s.shape) {
            case JoltShape::Box: d.shape = mge::ShapeType::Box; break;
            case JoltShape::Sphere: d.shape = mge::ShapeType::Sphere; break;
            case JoltShape::Capsule: d.shape = mge::ShapeType::Capsule; break;
            case JoltShape::Cylinder: d.shape = mge::ShapeType::Cylinder; break;
            }
            switch (s.motion) {
            case JoltMotion::Static: d.motion = mge::MotionType::Static; break;
            case JoltMotion::Kinematic: d.motion = mge::MotionType::Kinematic; break;
            case JoltMotion::Dynamic: d.motion = mge::MotionType::Dynamic; break;
            }
            d.halfExtents = s.halfExtents;
            d.radius = s.radius;
            d.halfHeight = s.halfHeight;
            d.mass = s.mass;
            d.friction = s.friction;
            d.restitution = s.restitution;
            d.linearDamping = s.linearDamping;
            d.angularDamping = s.angularDamping;
            d.gravityFactor = s.gravityFactor;
            d.sensor = s.sensor;
            d.continuous = s.continuous;
            d.userData = s.userData;
            d.collisionGroup = s.collisionGroup;
            return d;
        }

        class PyJoltWorld {
        public:
            explicit PyJoltWorld(const glm::vec3& gravity) : m_world(settingsOf(gravity)) {}

            void step(float dt) {
                if (dt <= 0.0f) return;
                m_world.step(dt);
                noteBroken();
            }
            std::size_t bodyCount() const { return m_world.bodyCount(); }

            std::uint32_t addBody(const JoltBodySettings& desc, const glm::vec3& position,
                                  const glm::quat& rotation) {
                const mge::BodyId id = m_world.addBody(toEngine(desc), position, rotation);
                if (!id.valid()) throw EngineError("Jolt: body creation failed");
                return id.value;
            }
            void removeBody(std::uint32_t body) { m_world.removeBody(checked(body)); }
            std::pair<glm::vec3, glm::quat> transform(std::uint32_t body) const {
                const mge::BodyId id = checked(body);
                return {m_world.position(id), m_world.rotation(id)};
            }
            void setTransform(std::uint32_t body, const std::optional<glm::vec3>& position,
                              const std::optional<glm::quat>& rotation) {
                const mge::BodyId id = checked(body);
                m_world.setTransform(id, position ? *position : m_world.position(id),
                                     rotation ? *rotation : m_world.rotation(id));
            }
            glm::vec3 velocity(std::uint32_t body) const { return m_world.linearVelocity(checked(body)); }
            void setVelocity(std::uint32_t body, const glm::vec3& velocity) {
                m_world.setLinearVelocity(checked(body), velocity);
            }
            void addImpulse(std::uint32_t body, const glm::vec3& impulse) {
                m_world.addImpulse(checked(body), impulse);
            }
            void addForce(std::uint32_t body, const glm::vec3& force) {
                m_world.addForce(checked(body), force);
            }

            std::uint32_t addJoint(std::uint32_t a, std::optional<std::uint32_t> b,
                                   const JoltJointSettings& s) {
                const mge::BodyId bodyA = checked(a);
                const mge::BodyId bodyB = b ? checked(*b) : mge::BodyId{};
                mge::JointId id;
                switch (s.type) {
                case JoltJoint::Fixed: {
                    mge::FixedJointDesc d;
                    d.breakForce = s.breakForce;
                    id = m_world.addFixedJoint(bodyA, bodyB, d);
                    break;
                }
                case JoltJoint::Hinge: {
                    mge::HingeJointDesc d;
                    d.breakForce = s.breakForce;
                    d.anchor = s.anchor;
                    d.axis = s.axis;
                    d.minAngle = s.minLimit.value_or(d.minAngle);
                    d.maxAngle = s.maxLimit.value_or(d.maxAngle);
                    d.motor = s.motor;
                    d.motorSpeed = s.motorSpeed;
                    d.maxMotorTorque = s.maxMotorForce;
                    id = m_world.addHingeJoint(bodyA, bodyB, d);
                    break;
                }
                case JoltJoint::Slider: {
                    mge::SliderJointDesc d;
                    d.breakForce = s.breakForce;
                    d.anchor = s.anchor;
                    d.axis = s.axis;
                    d.minDistance = s.minLimit.value_or(d.minDistance);
                    d.maxDistance = s.maxLimit.value_or(d.maxDistance);
                    d.motor = s.motor;
                    d.motorSpeed = s.motorSpeed;
                    d.maxMotorForce = s.maxMotorForce;
                    id = m_world.addSliderJoint(bodyA, bodyB, d);
                    break;
                }
                case JoltJoint::Ball: {
                    mge::BallJointDesc d;
                    d.breakForce = s.breakForce;
                    d.anchor = s.anchor;
                    id = m_world.addBallJoint(bodyA, bodyB, d);
                    break;
                }
                case JoltJoint::Distance: {
                    mge::DistanceJointDesc d;
                    d.breakForce = s.breakForce;
                    d.anchorA = s.anchor;
                    d.anchorB = s.anchorB;
                    d.minDistance = s.minLimit.value_or(d.minDistance);
                    d.maxDistance = s.maxLimit.value_or(d.maxDistance);
                    id = m_world.addDistanceJoint(bodyA, bodyB, d);
                    break;
                }
                }
                if (!id.valid()) throw EngineError("Jolt: joint creation failed");
                m_joints[id.value] = s.type;
                return id.value;
            }
            // Broken joints are already gone: removing one is not an error
            void removeJoint(std::uint32_t joint) {
                known(joint);
                if (m_world.contains(mge::JointId{joint})) m_world.removeJoint(mge::JointId{joint});
            }
            float jointPosition(std::uint32_t joint) const {
                const JoltJoint type = known(joint);
                if (!m_world.contains(mge::JointId{joint})) return 0.0f;
                if (type == JoltJoint::Slider) return m_world.sliderPosition(mge::JointId{joint});
                return type == JoltJoint::Hinge ? m_world.hingeAngle(mge::JointId{joint}) : 0.0f;
            }
            bool jointIsBroken(std::uint32_t joint) const {
                known(joint);
                return m_broken.count(joint) != 0;
            }

            std::optional<JoltRayHit> raycast(const glm::vec3& origin, const glm::vec3& direction,
                                              float maxDistance) const {
                if (glm::length(direction) <= 0.0f) throw nb::value_error("raycast(): the direction is zero");
                const std::optional<mge::PhysicsRayHit> hit =
                    m_world.raycast(mge::Ray(origin, glm::normalize(direction)), maxDistance);
                if (!hit) return std::nullopt;
                return JoltRayHit{hit->body.value, hit->distance, hit->point, hit->normal};
            }

            void setBody(nb::handle world, nb::handle entity, const JoltBodySettings& desc) {
                mge::Registry& registry = registryOf(world);
                const mge::Entity e = entityOf(entity);
                if (!registry.valid(e)) throw nb::value_error("The entity isn't alive");
                mge::JoltBody body;
                body.desc = toEngine(desc);
                registry.add<mge::JoltBody>(e, body);
            }
            std::optional<std::uint32_t> bodyOf(nb::handle world, nb::handle entity) const {
                const mge::JoltBody* body = registryOf(world).tryGet<mge::JoltBody>(entityOf(entity));
                if (!body || !m_world.contains(body->body)) return std::nullopt;
                return body->body.value;
            }
            void stepWorld(nb::handle world, float dt) {
                if (dt <= 0.0f) return;
                mge::stepJolt(registryOf(world), m_world, dt);
                noteBroken();
            }

        private:
            static mge::JoltSettings settingsOf(const glm::vec3& gravity) {
                mge::JoltSettings settings;
                settings.gravity = gravity;
                return settings;
            }
            mge::BodyId checked(std::uint32_t body) const {
                const mge::BodyId id{body};
                if (!id.valid() || !m_world.contains(id))
                    throw nb::key_error(("No body " + std::to_string(body)).c_str());
                return id;
            }
            JoltJoint known(std::uint32_t joint) const {
                const auto it = m_joints.find(joint);
                if (it == m_joints.end()) throw nb::key_error(("No joint " + std::to_string(joint)).c_str());
                return it->second;
            }
            void noteBroken() {
                for (const mge::JointId joint : m_world.brokenJoints()) m_broken.insert(joint.value);
            }

            mge::JoltWorld m_world;
            std::map<std::uint32_t, JoltJoint> m_joints; // Every joint made, also the broken ones
            std::set<std::uint32_t> m_broken;
        };
#else
        constexpr bool kHasJolt = false;

        // The constructor raises, so no other member is ever called
        class PyJoltWorld {
        public:
            explicit PyJoltWorld(const glm::vec3&) { unsupported(); }
            void step(float) { unsupported(); }
            std::size_t bodyCount() const { unsupported(); }
            std::uint32_t addBody(const JoltBodySettings&, const glm::vec3&, const glm::quat&) {
                unsupported();
            }
            void removeBody(std::uint32_t) { unsupported(); }
            std::pair<glm::vec3, glm::quat> transform(std::uint32_t) const { unsupported(); }
            void setTransform(std::uint32_t, const std::optional<glm::vec3>&,
                              const std::optional<glm::quat>&) {
                unsupported();
            }
            glm::vec3 velocity(std::uint32_t) const { unsupported(); }
            void setVelocity(std::uint32_t, const glm::vec3&) { unsupported(); }
            void addImpulse(std::uint32_t, const glm::vec3&) { unsupported(); }
            void addForce(std::uint32_t, const glm::vec3&) { unsupported(); }
            std::uint32_t addJoint(std::uint32_t, std::optional<std::uint32_t>, const JoltJointSettings&) {
                unsupported();
            }
            void removeJoint(std::uint32_t) { unsupported(); }
            float jointPosition(std::uint32_t) const { unsupported(); }
            bool jointIsBroken(std::uint32_t) const { unsupported(); }
            std::optional<JoltRayHit> raycast(const glm::vec3&, const glm::vec3&, float) const {
                unsupported();
            }
            void setBody(nb::handle, nb::handle, const JoltBodySettings&) { unsupported(); }
            std::optional<std::uint32_t> bodyOf(nb::handle, nb::handle) const { unsupported(); }
            void stepWorld(nb::handle, float) { unsupported(); }

        private:
            [[noreturn]] static void unsupported() {
                throw EngineError("Jolt physics is not built in (configure with -DMGE_WITH_JOLT=ON)");
            }
        };
#endif
    } // namespace

    void initJolt(nb::module_& m) {
        m.def(
            "jolt_available", [] { return kHasJolt; },
            "Whether this build has Jolt physics (-DMGE_WITH_JOLT=ON). Without it JoltWorld() raises.");

        nb::enum_<JoltShape>(m, "JoltShape")
            .value("BOX", JoltShape::Box)
            .value("SPHERE", JoltShape::Sphere)
            .value("CAPSULE", JoltShape::Capsule, "Along local y: radius + half_height of the cylinder part.")
            .value("CYLINDER", JoltShape::Cylinder, "Along local y.");
        nb::enum_<JoltMotion>(m, "JoltMotion")
            .value("STATIC", JoltMotion::Static)
            .value("KINEMATIC", JoltMotion::Kinematic)
            .value("DYNAMIC", JoltMotion::Dynamic);
        nb::enum_<JoltJoint>(m, "JoltJointType")
            .value("FIXED", JoltJoint::Fixed)
            .value("HINGE", JoltJoint::Hinge, "Around axis through anchor; limits in radians.")
            .value("SLIDER", JoltJoint::Slider, "Along axis; limits in metres.")
            .value("BALL", JoltJoint::Ball)
            .value(
                "DISTANCE", JoltJoint::Distance,
                "Between anchor (on a) and anchor_b (on b); limits in metres, by default the distance now.");

        using Body = JoltBodySettings;
        const Body body;
        nb::class_<Body>(m, "JoltBodyDesc")
            .def(
                "__init__",
                [](Body* self, JoltShape shape, JoltMotion motion, const glm::vec3& halfExtents, float radius,
                   float halfHeight, float mass, float friction, float restitution, float linearDamping,
                   float angularDamping, float gravityFactor, bool sensor, bool continuous,
                   std::uint32_t userData, std::uint32_t collisionGroup) {
                    new (self) Body{shape,         motion,   halfExtents, radius,        halfHeight,
                                    mass,          friction, restitution, linearDamping, angularDamping,
                                    gravityFactor, sensor,   continuous,  userData,      collisionGroup};
                },
                nb::arg("shape") = body.shape, nb::arg("motion") = body.motion,
                nb::arg("half_extents") = body.halfExtents, nb::arg("radius") = body.radius,
                nb::arg("half_height") = body.halfHeight, nb::arg("mass") = body.mass,
                nb::arg("friction") = body.friction, nb::arg("restitution") = body.restitution,
                nb::arg("linear_damping") = body.linearDamping,
                nb::arg("angular_damping") = body.angularDamping,
                nb::arg("gravity_factor") = body.gravityFactor, nb::arg("sensor") = body.sensor,
                nb::arg("continuous") = body.continuous, nb::arg("user_data") = body.userData,
                nb::arg("collision_group") = body.collisionGroup, "By default, a dynamic 1 m box.")
            .def_rw("shape", &Body::shape)
            .def_rw("motion", &Body::motion)
            .def_rw("half_extents", &Body::halfExtents, "Box.")
            .def_rw("radius", &Body::radius, "Sphere, capsule, cylinder.")
            .def_rw("half_height", &Body::halfHeight, "Capsule, cylinder.")
            .def_rw("mass", &Body::mass, "kg; 0 = from the volume at 1000 kg/m^3.")
            .def_rw("friction", &Body::friction)
            .def_rw("restitution", &Body::restitution)
            .def_rw("linear_damping", &Body::linearDamping)
            .def_rw("angular_damping", &Body::angularDamping)
            .def_rw("gravity_factor", &Body::gravityFactor)
            .def_rw("sensor", &Body::sensor, "Doesn't collide.")
            .def_rw("continuous", &Body::continuous, "Against tunnelling (fast projectiles).")
            .def_rw("user_data", &Body::userData)
            .def_rw("collision_group", &Body::collisionGroup,
                    "Bodies sharing a non-zero group never collide.");

        using Joint = JoltJointSettings;
        const Joint joint;
        nb::class_<Joint>(m, "JoltJointDesc")
            .def(
                "__init__",
                [](Joint* self, JoltJoint type, const glm::vec3& anchor, const glm::vec3& axis,
                   const glm::vec3& anchorB, std::optional<float> minLimit, std::optional<float> maxLimit,
                   bool motor, float motorSpeed, float maxMotorForce, float breakForce) {
                    new (self) Joint{type,     anchor, axis,       anchorB,       minLimit,
                                     maxLimit, motor,  motorSpeed, maxMotorForce, breakForce};
                },
                nb::arg("type") = joint.type, nb::arg("anchor") = joint.anchor, nb::arg("axis") = joint.axis,
                nb::arg("anchor_b") = joint.anchorB, nb::arg("min_limit") = nb::none(),
                nb::arg("max_limit") = nb::none(), nb::arg("motor") = joint.motor,
                nb::arg("motor_speed") = joint.motorSpeed, nb::arg("max_motor_force") = joint.maxMotorForce,
                nb::arg("break_force") = joint.breakForce, "Anchors and axes are in world space.")
            .def_rw("type", &Joint::type)
            .def_rw("anchor", &Joint::anchor)
            .def_rw("axis", &Joint::axis)
            .def_rw("anchor_b", &Joint::anchorB)
            .def_rw("min_limit", &Joint::minLimit, nb::arg().none(), "None = no limit.")
            .def_rw("max_limit", &Joint::maxLimit, nb::arg().none(), "None = no limit.")
            .def_rw("motor", &Joint::motor)
            .def_rw("motor_speed", &Joint::motorSpeed, "rad/s or m/s.")
            .def_rw("max_motor_force", &Joint::maxMotorForce, "N·m or N.")
            .def_rw("break_force", &Joint::breakForce, "N; 0 = unbreakable.");

        nb::class_<JoltRayHit>(m, "JoltRayHit")
            .def_ro("body", &JoltRayHit::body)
            .def_ro("distance", &JoltRayHit::distance)
            .def_ro("point", &JoltRayHit::point)
            .def_ro("normal", &JoltRayHit::normal);

        using World = PyJoltWorld;
        nb::class_<World>(m, "JoltWorld",
                          "Rigid bodies that rotate and joints, on Jolt Physics. Deterministic. Bodies and "
                          "joints are ints; an unknown one raises KeyError.")
            .def(nb::init<const glm::vec3&>(), nb::arg("gravity") = glm::vec3(0.0f, -9.81f, 0.0f))
            .def("step", &World::step, nb::arg("dt"))
            .def_prop_ro("body_count", &World::bodyCount)
            .def("add_body", &World::addBody, nb::arg("desc"), nb::arg("position"),
                 nb::arg("rotation") = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
            .def("remove_body", &World::removeBody, nb::arg("body"))
            .def("transform", &World::transform, nb::arg("body"), "(position, rotation)")
            .def("set_transform", &World::setTransform, nb::arg("body"), nb::arg("position") = nb::none(),
                 nb::arg("rotation") = nb::none(), "Teleports it; None keeps the current value.")
            .def("velocity", &World::velocity, nb::arg("body"))
            .def("set_velocity", &World::setVelocity, nb::arg("body"), nb::arg("velocity"))
            .def("add_impulse", &World::addImpulse, nb::arg("body"), nb::arg("impulse"))
            .def("add_force", &World::addForce, nb::arg("body"), nb::arg("force"), "Until the next step.")
            .def("add_joint", &World::addJoint, nb::arg("a"), nb::arg("b").none(), nb::arg("desc"),
                 "b=None attaches a to the world.")
            .def("remove_joint", &World::removeJoint, nb::arg("joint"))
            .def("joint_position", &World::jointPosition, nb::arg("joint"),
                 "Hinge angle (radians) or slider position (metres) since creation; 0 for other joints.")
            .def("joint_is_broken", &World::jointIsBroken, nb::arg("joint"))
            .def("raycast", &World::raycast, nb::arg("origin"), nb::arg("direction"),
                 nb::arg("max_distance") = 1000.0f)
            .def("set_body", &World::setBody, nb::arg("world"), nb::arg("entity"), nb::arg("desc"),
                 nb::sig("def set_body(self, world: World, entity: Entity, desc: JoltBodyDesc) -> None"),
                 "Gives an entity a body, created at its Transform by the next step_world().")
            .def("body_of", &World::bodyOf, nb::arg("world"), nb::arg("entity"),
                 nb::sig("def body_of(self, world: World, entity: Entity) -> int | None"),
                 "The body of an entity, or None before the first step_world().")
            .def("step_world", &World::stepWorld, nb::arg("world"), nb::arg("dt"),
                 nb::sig("def step_world(self, world: World, dt: float) -> None"),
                 "step() for entities: creates and removes their bodies, moves the kinematic ones to their "
                 "Transform and writes the dynamic ones back to it. Call it in on_fixed_update.");
    }

} // namespace mge::python
