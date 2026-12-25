// The engine's own rigid bodies for Python (#507, headless), mirroring the C API's Physics functions
#include "Common.h"
#include "Ecs.h"

#include <mge/physics/MeshCollider.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        struct CollisionMesh {
            std::shared_ptr<const mge::MeshCollider> collider;
        };

        std::shared_ptr<const mge::MeshCollider> makeCollider(const std::vector<glm::vec3>& positions,
                                                              const std::vector<std::uint32_t>& indices) {
            auto collider = std::make_shared<mge::MeshCollider>();
            for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
                if (indices[i] >= positions.size() || indices[i + 1] >= positions.size() ||
                    indices[i + 2] >= positions.size()) {
                    throw nb::index_error("CollisionMesh: index past the last position");
                }
                collider->addTriangle(positions[indices[i]], positions[indices[i + 1]],
                                      positions[indices[i + 2]]);
            }
            if (collider->empty()) {
                throw nb::value_error("CollisionMesh: no triangle with an area");
            }
            collider->build();
            return collider;
        }

        enum class JointType {
            Fixed,
            Hinge,
            Slider,
            Ball,
            Distance,
            Cone
        };

        struct JointSettings {
            JointType type = JointType::Fixed;
            glm::vec3 anchor{0.0f};
            std::optional<glm::vec3> axis; // Without a value, as the rest: the default of the type
            glm::vec3 anchorB{0.0f};
            std::optional<float> minLimit;
            std::optional<float> maxLimit;
            bool motor = false;
            float motorSpeed = 0.0f;
            float maxMotorForce = 1e4f;
            float breakForce = 0.0f;
            float coneAngle = mge::ConeJointDesc{}.coneAngle;
            float frequency = 0.0f;
            float damping = 0.0f;
            bool collideConnected = false;
        };

        mge::Entity entityOf(mge::Registry& registry, const PyEntity& entity) {
            const mge::Entity e = idToEntity(entity.id);
            if (!registry.valid(e)) throw nb::key_error("PhysicsWorld.add_joint: no such entity");
            return e;
        }

        std::uint32_t addJoint(mge::PhysicsWorld& physics, nb::handle world, const PyEntity& a,
                               std::optional<PyEntity> b, const JointSettings& s) {
            mge::Registry& registry = registryOf(world);
            const mge::Entity bodyA = entityOf(registry, a);
            const mge::Entity bodyB = b ? entityOf(registry, *b) : mge::kNullEntity;
            const auto common = [&](auto joint) {
                joint.breakForce = s.breakForce;
                joint.collideConnected = s.collideConnected;
                return joint;
            };
            mge::JointId id;
            switch (s.type) {
            case JointType::Fixed:
                id = physics.addFixedJoint(registry, bodyA, bodyB, common(mge::FixedJointDesc{}));
                break;
            case JointType::Hinge: {
                auto joint = common(mge::HingeJointDesc{});
                joint.anchor = s.anchor;
                joint.axis = s.axis.value_or(joint.axis);
                joint.minAngle = s.minLimit.value_or(joint.minAngle);
                joint.maxAngle = s.maxLimit.value_or(joint.maxAngle);
                joint.motor = s.motor;
                joint.motorSpeed = s.motorSpeed;
                joint.maxMotorTorque = s.maxMotorForce;
                id = physics.addHingeJoint(registry, bodyA, bodyB, joint);
                break;
            }
            case JointType::Slider: {
                auto joint = common(mge::SliderJointDesc{});
                joint.anchor = s.anchor;
                joint.axis = s.axis.value_or(joint.axis);
                joint.minDistance = s.minLimit.value_or(joint.minDistance);
                joint.maxDistance = s.maxLimit.value_or(joint.maxDistance);
                joint.motor = s.motor;
                joint.motorSpeed = s.motorSpeed;
                joint.maxMotorForce = s.maxMotorForce;
                id = physics.addSliderJoint(registry, bodyA, bodyB, joint);
                break;
            }
            case JointType::Ball: {
                auto joint = common(mge::BallJointDesc{});
                joint.anchor = s.anchor;
                id = physics.addBallJoint(registry, bodyA, bodyB, joint);
                break;
            }
            case JointType::Distance: {
                auto joint = common(mge::DistanceJointDesc{});
                joint.anchorA = s.anchor;
                joint.anchorB = s.anchorB;
                joint.minDistance = s.minLimit.value_or(joint.minDistance);
                joint.maxDistance = s.maxLimit.value_or(joint.maxDistance);
                joint.frequency = s.frequency;
                joint.damping = s.damping;
                id = physics.addDistanceJoint(registry, bodyA, bodyB, joint);
                break;
            }
            case JointType::Cone: {
                auto joint = common(mge::ConeJointDesc{});
                joint.anchor = s.anchor;
                joint.twistAxis = s.axis.value_or(joint.twistAxis);
                joint.coneAngle = s.coneAngle;
                joint.twistMin = s.minLimit.value_or(joint.twistMin);
                joint.twistMax = s.maxLimit.value_or(joint.twistMax);
                id = physics.addConeJoint(registry, bodyA, bodyB, joint);
                break;
            }
            }
            if (!id.valid()) {
                throw nb::value_error("PhysicsWorld.add_joint: it needs two different entities with a "
                                      "RigidBody and a Transform, and an axis that isn't zero");
            }
            return id.value;
        }

        void initJoints(nb::module_& m) {
            nb::enum_<JointType>(m, "JointType")
                .value("FIXED", JointType::Fixed)
                .value("HINGE", JointType::Hinge, "Around axis through anchor; limits in radians.")
                .value("SLIDER", JointType::Slider, "Along axis; limits in metres.")
                .value("BALL", JointType::Ball, "At anchor.")
                .value("DISTANCE", JointType::Distance,
                       "Between anchor (on a) and anchor_b (on b); limits in metres, by default the distance "
                       "now.")
                .value("CONE", JointType::Cone,
                       "A ball that leans up to cone_angle from axis; the limits are of its twist.");

            using Joint = JointSettings;
            const Joint joint;
            nb::class_<Joint>(m, "JointDesc")
                .def(
                    "__init__",
                    [](Joint* self, JointType type, const glm::vec3& anchor, std::optional<glm::vec3> axis,
                       const glm::vec3& anchorB, std::optional<float> minLimit, std::optional<float> maxLimit,
                       bool motor, float motorSpeed, float maxMotorForce, float breakForce, float coneAngle,
                       float frequency, float damping, bool collideConnected) {
                        new (self) Joint{type,      anchor,    axis,       anchorB,         minLimit,
                                         maxLimit,  motor,     motorSpeed, maxMotorForce,   breakForce,
                                         coneAngle, frequency, damping,    collideConnected};
                    },
                    nb::arg("type") = joint.type, nb::arg("anchor") = joint.anchor,
                    nb::arg("axis") = nb::none(), nb::arg("anchor_b") = joint.anchorB,
                    nb::arg("min_limit") = nb::none(), nb::arg("max_limit") = nb::none(),
                    nb::arg("motor") = joint.motor, nb::arg("motor_speed") = joint.motorSpeed,
                    nb::arg("max_motor_force") = joint.maxMotorForce,
                    nb::arg("break_force") = joint.breakForce, nb::arg("cone_angle") = joint.coneAngle,
                    nb::arg("frequency") = joint.frequency, nb::arg("damping") = joint.damping,
                    nb::arg("collide_connected") = joint.collideConnected,
                    "Anchors and axes are in world space.")
                .def_rw("type", &Joint::type)
                .def_rw("anchor", &Joint::anchor)
                .def_rw("axis", &Joint::axis, nb::arg().none(), "None = the default of the type.")
                .def_rw("anchor_b", &Joint::anchorB)
                .def_rw("min_limit", &Joint::minLimit, nb::arg().none(), "None = the default of the type.")
                .def_rw("max_limit", &Joint::maxLimit, nb::arg().none(), "None = the default of the type.")
                .def_rw("motor", &Joint::motor, "Hinge, slider.")
                .def_rw("motor_speed", &Joint::motorSpeed, "rad/s or m/s.")
                .def_rw("max_motor_force", &Joint::maxMotorForce, "N·m or N.")
                .def_rw("break_force", &Joint::breakForce, "N; 0 = unbreakable.")
                .def_rw("cone_angle", &Joint::coneAngle, "Radians.")
                .def_rw("frequency", &Joint::frequency, "Distance, in Hz: above 0 it is a spring.")
                .def_rw("damping", &Joint::damping, "Distance: 0 to 1.")
                .def_rw("collide_connected", &Joint::collideConnected,
                        "Whether the two bodies also collide with each other.");
        }

        void stepPhysics(mge::PhysicsWorld& physics, nb::handle world, float dt, nb::handle voxels) {
            if (!(dt >= 0.0f)) throw nb::value_error("PhysicsWorld.step: dt must be >= 0");
            physics.setVoxels(voxels.is_none() ? mge::SolidQuery{} : solidQueryOf(voxels));
            physics.step(registryOf(world), dt);
            physics.setVoxels({}); // Nothing keeps `voxels` after the call
        }

        struct BodyRaycastHit {
            std::optional<PyEntity> entity;
            glm::vec3 point{0.0f};
            glm::vec3 normal{0.0f};
            float distance = 0.0f;
        };

        std::optional<BodyRaycastHit> raycast(mge::PhysicsWorld& physics, nb::handle world,
                                              const glm::vec3& origin, const glm::vec3& direction,
                                              float maxDistance, std::optional<PyEntity> ignore,
                                              nb::handle voxels) {
            const float length = glm::length(direction);
            if (!(length > 0.0f)) throw nb::value_error("PhysicsWorld.raycast: direction can't be zero");
            physics.setVoxels(voxels.is_none() ? mge::SolidQuery{} : solidQueryOf(voxels));
            const auto hit = physics.raycast(registryOf(world), mge::Ray{origin, direction / length},
                                             maxDistance, ignore ? ignore->toEngine() : mge::kNullEntity);
            physics.setVoxels({});
            if (!hit) return std::nullopt;
            BodyRaycastHit result{std::nullopt, hit->point, hit->normal, hit->distance};
            if (!hit->entity.isNull()) result.entity = PyEntity(hit->entity);
            return result;
        }
    } // namespace

    void initPhysics(nb::module_& m) {
        nb::enum_<mge::ShapeType>(m, "BodyShape")
            .value("BOX", mge::ShapeType::Box)
            .value("SPHERE", mge::ShapeType::Sphere)
            .value("CAPSULE", mge::ShapeType::Capsule)
            .value("MESH", mge::ShapeType::Mesh);

        nb::class_<CollisionMesh>(m, "CollisionMesh",
                                  "Triangles that bodies collide with, in the space of their body")
            .def(
                "__init__",
                [](CollisionMesh* self, const std::vector<glm::vec3>& positions,
                   const std::vector<std::uint32_t>& indices) {
                    new (self) CollisionMesh{makeCollider(positions, indices)};
                },
                nb::arg("positions"), nb::arg("indices"))
            .def_prop_ro("triangle_count",
                         [](const CollisionMesh& mesh) { return mesh.collider->triangleCount(); });

        // --- RigidBody ---
        nb::class_<mge::RigidBody>(m, "RigidBody")
            .def(nb::init<>())
            .def(
                "__init__",
                [](mge::RigidBody* self, const glm::vec3& vel, float mass, float restitution, float gravScale,
                   bool useGrav, bool kinematic) {
                    new (self) mge::RigidBody();
                    self->velocity = vel;
                    self->mass = kinematic ? 0.0f : mass;
                    self->restitution = restitution;
                    self->gravityScale = useGrav ? gravScale : 0.0f;
                },
                nb::arg("velocity") = glm::vec3(0.0f), nb::arg("mass") = 1.0f, nb::arg("restitution") = 0.0f,
                nb::arg("gravity_scale") = 1.0f, nb::arg("use_gravity") = true,
                nb::arg("is_kinematic") = false)
            .def_rw("velocity", &mge::RigidBody::velocity)
            .def_rw("mass", &mge::RigidBody::mass)
            .def_rw("restitution", &mge::RigidBody::restitution)
            .def_rw("gravity_scale", &mge::RigidBody::gravityScale)
            .def_prop_rw(
                "use_gravity", [](const mge::RigidBody& rb) { return rb.gravityScale > 0.0f; },
                [](mge::RigidBody& rb, bool use) {
                    if (!use) {
                        rb.gravityScale = 0.0f;
                    } else if (rb.gravityScale == 0.0f) {
                        rb.gravityScale = 1.0f;
                    }
                })
            .def_prop_rw(
                "is_kinematic", [](const mge::RigidBody& rb) { return rb.mass <= 0.0f; },
                [](mge::RigidBody& rb, bool kin) {
                    if (kin) {
                        rb.mass = 0.0f;
                    } else if (rb.mass <= 0.0f) {
                        rb.mass = 1.0f;
                    }
                })
            .def_rw("friction", &mge::RigidBody::friction)
            .def_rw("linear_damping", &mge::RigidBody::linearDamping)
            .def_ro("grounded", &mge::RigidBody::grounded)
            .def_rw("shape", &mge::RigidBody::shape)
            .def_rw("half_extents", &mge::RigidBody::halfExtents, "Box")
            .def_rw("radius", &mge::RigidBody::radius, "Sphere and capsule")
            .def_rw("height", &mge::RigidBody::height, "Capsule, with both caps")
            .def_prop_rw(
                "mesh",
                [](const mge::RigidBody& rb) -> std::optional<CollisionMesh> {
                    if (!rb.mesh) return std::nullopt;
                    return CollisionMesh{rb.mesh};
                },
                [](mge::RigidBody& rb, std::optional<CollisionMesh> mesh) {
                    rb.mesh = mesh ? mesh->collider : nullptr;
                },
                nb::arg("mesh").none())
            .def_rw("rotates", &mge::RigidBody::rotates,
                    "Turned by contacts and impulses (the factories set it); False = always axis-aligned")
            .def_rw("angular_damping", &mge::RigidBody::angularDamping)
            .def_rw("angular_velocity", &mge::RigidBody::angularVelocity, "rad/s around the world's axes")
            .def_rw("can_sleep", &mge::RigidBody::canSleep)
            .def_ro("sleeping", &mge::RigidBody::sleeping, "At rest: it costs nothing until it is disturbed")
            .def("wake", &mge::RigidBody::wake,
                 "Only after changes that aren't of the velocity or the Transform, such as gravity_scale")
            .def_static("box", &mge::RigidBody::box, nb::arg("half_extents"), nb::arg("mass") = 1.0f,
                        "A box that rotates (mass 0 = static, or a platform when it has a velocity).")
            .def_static("sphere", &mge::RigidBody::sphere, nb::arg("radius"), nb::arg("mass") = 1.0f)
            .def_static("capsule", &mge::RigidBody::capsule, nb::arg("radius"), nb::arg("height"),
                        nb::arg("mass") = 1.0f, "Along local y; `height` includes both caps.")
            .def_static(
                "static_mesh",
                [](const CollisionMesh& mesh) { return mge::RigidBody::staticMesh(mesh.collider); },
                nb::arg("mesh"), "Level geometry: it never moves.")
            .def(
                "apply_impulse",
                [](mge::RigidBody& rb, const glm::vec3& impulse, std::optional<glm::vec3> point,
                   const mge::Transform* transform) {
                    if (!point) {
                        rb.applyImpulse(impulse);
                        return;
                    }
                    if (!transform) {
                        throw nb::value_error("apply_impulse: a point needs the body's transform");
                    }
                    rb.applyImpulse(impulse, *point - transform->position, transform->rotation);
                },
                nb::arg("impulse"), nb::arg("point") = nb::none(), nb::arg("transform") = nb::none(),
                "In kg·m/s, through the center or, with the body's transform, at a point of the world.")
            .def(
                "add_force",
                [](mge::RigidBody& rb, const glm::vec3& force, std::optional<glm::vec3> point,
                   const mge::Transform* transform) {
                    if (!point) {
                        rb.addForce(force);
                        return;
                    }
                    if (!transform) throw nb::value_error("add_force: a point needs the body's transform");
                    rb.addForce(force, *point - transform->position);
                },
                nb::arg("force"), nb::arg("point") = nb::none(), nb::arg("transform") = nb::none(),
                "In N, over the next step only: call it before each one. Through the center or, with the "
                "body's transform, at a point of the world.")
            .def("__repr__", [](const mge::RigidBody& rb) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "RigidBody(mass=%.1f, vel=[%.1f, %.1f, %.1f])",
                              static_cast<double>(rb.mass), static_cast<double>(rb.velocity.x),
                              static_cast<double>(rb.velocity.y), static_cast<double>(rb.velocity.z));
                return std::string(buf);
            });

        initJoints(m);
        nb::class_<BodyRaycastHit>(m, "BodyRaycastHit")
            .def_ro("entity", &BodyRaycastHit::entity, "None = the voxels.")
            .def_ro("point", &BodyRaycastHit::point)
            .def_ro("normal", &BodyRaycastHit::normal)
            .def_ro("distance", &BodyRaycastHit::distance, "0 if the ray starts inside.");
        nb::class_<mge::PhysicsWorld>(m, "PhysicsWorld",
                                      "Moves the entities with a RigidBody and a Transform. Step it from the "
                                      "Fixed phase; headless and deterministic.")
            .def(
                "__init__",
                [](mge::PhysicsWorld* self, const glm::vec3& gravity, int substeps) {
                    mge::PhysicsSettings settings;
                    settings.gravity = gravity;
                    settings.substeps = substeps;
                    new (self) mge::PhysicsWorld(settings);
                },
                nb::arg("gravity") = glm::vec3(0.0f, -28.0f, 0.0f), nb::arg("substeps") = 4)
            .def_prop_rw(
                "gravity", [](const mge::PhysicsWorld& w) { return w.settings().gravity; },
                [](mge::PhysicsWorld& w, const glm::vec3& gravity) { w.settings().gravity = gravity; })
            .def_prop_rw(
                "substeps", [](const mge::PhysicsWorld& w) { return w.settings().substeps; },
                [](mge::PhysicsWorld& w, int substeps) { w.settings().substeps = substeps; },
                "For bodies that rotate: more for taller stacks and faster spins")
            .def_prop_rw(
                "sleep_velocity", [](const mge::PhysicsWorld& w) { return w.settings().sleepVelocity; },
                [](mge::PhysicsWorld& w, float velocity) { w.settings().sleepVelocity = velocity; },
                "Bodies that rotate and for sleep_delay seconds go nowhere faster than this sleep. 0 = "
                "never.")
            .def_prop_rw(
                "sleep_delay", [](const mge::PhysicsWorld& w) { return w.settings().sleepDelay; },
                [](mge::PhysicsWorld& w, float delay) { w.settings().sleepDelay = delay; })
            .def_prop_ro("sleeping_count", &mge::PhysicsWorld::sleepingCount)
            .def_prop_rw(
                "wind", [](const mge::PhysicsWorld& w) { return w.settings().wind; },
                [](mge::PhysicsWorld& w, const glm::vec3& wind) { w.settings().wind = wind; },
                "Speed of the air in m/s, which moves soft bodies. Change it a bit all the time to have "
                "gusts.")
            .def_prop_rw(
                "soft_substeps", [](const mge::PhysicsWorld& w) { return w.settings().softSubsteps; },
                [](mge::PhysicsWorld& w, int substeps) { w.settings().softSubsteps = substeps; },
                "For soft bodies: more for longer ropes and larger cloths.")
            .def("add_joint", &addJoint, nb::arg("world"), nb::arg("a"), nb::arg("b").none(), nb::arg("desc"),
                 "Holds a and b together where they are now, or a to the world if b is None. Returns the "
                 "joint, an int.")
            .def("remove_joint",
                 [](mge::PhysicsWorld& w, std::uint32_t joint) { w.removeJoint(mge::JointId{joint}); })
            .def(
                "joint_exists",
                [](const mge::PhysicsWorld& w, std::uint32_t joint) {
                    return w.contains(mge::JointId{joint});
                },
                "False once it was removed, broke or lost one of its bodies.")
            .def(
                "set_motor",
                [](mge::PhysicsWorld& w, std::uint32_t joint, bool enabled, float speed) {
                    if (!w.contains(mge::JointId{joint})) {
                        throw nb::key_error("PhysicsWorld.set_motor: no such joint");
                    }
                    w.setMotor(mge::JointId{joint}, enabled, speed);
                },
                nb::arg("joint"), nb::arg("enabled"), nb::arg("speed") = 0.0f, "rad/s or m/s")
            .def(
                "joint_position",
                [](const mge::PhysicsWorld& w, std::uint32_t joint) {
                    return w.hingeAngle(mge::JointId{joint}) + w.sliderPosition(mge::JointId{joint});
                },
                "Hinge angle (radians) or slider position (metres) since creation; 0 for other joints.")
            .def_prop_ro("joint_count", &mge::PhysicsWorld::jointCount)
            .def_prop_ro(
                "broken_joints",
                [](const mge::PhysicsWorld& w) {
                    std::vector<std::uint32_t> joints;
                    for (const mge::JointId joint : w.brokenJoints()) {
                        joints.push_back(joint.value);
                    }
                    return joints;
                },
                "Those that broke in the last step.")
            .def("shift_origin", &mge::PhysicsWorld::shiftOrigin, nb::arg("shift"),
                 "After a rebase of a floating origin: moves what holds bodies to the world.")
            .def("raycast", &raycast, nb::arg("world"), nb::arg("origin"), nb::arg("direction"),
                 nb::arg("max_distance"), nb::arg("ignore") = nb::none(), nb::arg("voxels") = nb::none(),
                 "The first body, or solid block of `voxels`, that the ray meets. It goes through the entity "
                 "`ignore`, such as the one it comes from.")
            .def("step", &stepPhysics, nb::arg("world"), nb::arg("dt"), nb::arg("voxels") = nb::none(),
                 "Bodies also collide with the solid blocks of `voxels` (a VoxelWorld).");
    }

} // namespace mge::python
