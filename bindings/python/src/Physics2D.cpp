// 2D rigid bodies for Python (#510, headless), mirroring the C API's Physics2D functions
#include "Common.h"
#include "Ecs.h"

#include <mge/physics/PhysicsWorld2D.h>
#include <mge/physics/TileCollision2D.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        enum class Tile2D {
            Empty,
            Solid,
            OneWay,
            SlopeUp,
            SlopeDown,
            SlopeUpLow,
            SlopeUpHigh,
            SlopeDownHigh,
            SlopeDownLow
        };

        mge::TileShape shapeOf(Tile2D tile) {
            switch (tile) {
            case Tile2D::Empty: break;
            case Tile2D::Solid: return mge::TileShape::solid();
            case Tile2D::OneWay: return mge::TileShape::oneWay();
            case Tile2D::SlopeUp: return mge::TileShape::slopeUp45();
            case Tile2D::SlopeDown: return mge::TileShape::slopeDown45();
            case Tile2D::SlopeUpLow: return mge::TileShape::slopeUpShallowLow();
            case Tile2D::SlopeUpHigh: return mge::TileShape::slopeUpShallowHigh();
            case Tile2D::SlopeDownHigh: return mge::TileShape::slopeDownShallowHigh();
            case Tile2D::SlopeDownLow: return mge::TileShape::slopeDownShallowLow();
            }
            return mge::TileShape::empty();
        }

        struct Hit {
            std::optional<PyEntity> entity;
            glm::vec2 point{0.0f};
            glm::vec2 normal{0.0f};
            float distance = 0.0f;
        };

        struct Event {
            PyEntity trigger;
            PyEntity other;
            bool entered = true;
        };

        enum class JointType2D {
            Weld,
            Revolute,
            Distance
        };

        struct JointSettings2D {
            JointType2D type = JointType2D::Weld;
            glm::vec2 anchor{0.0f};
            glm::vec2 anchorB{0.0f};
            std::optional<float> minLimit; // Without a value: the default of the type
            std::optional<float> maxLimit;
            bool motor = false;
            float motorSpeed = 0.0f;
            float maxMotorTorque = mge::RevoluteJoint2DDesc{}.maxMotorTorque;
            float breakForce = 0.0f;
            float frequency = 0.0f;
            float damping = 0.0f;
            bool collideConnected = false;
        };

        // The physics together with what it collides with, as in the C API
        class PyPhysicsWorld2D {
        public:
            PyPhysicsWorld2D(const glm::vec2& gravity, int substeps, float unit) {
                m_physics.settings.gravity = gravity;
                setSubsteps(substeps);
                setUnit(unit);
                m_ground.shape = [this](const glm::ivec2& tile) {
                    if (tile.x < 0 || tile.y < 0) return mge::TileShape::empty();
                    const auto x = static_cast<std::size_t>(tile.x);
                    const auto y = static_cast<std::size_t>(tile.y);
                    return y < m_rows.size() && x < m_rows[y].size() ? m_rows[y][x] : mge::TileShape::empty();
                };
            }
            PyPhysicsWorld2D(const PyPhysicsWorld2D&) = delete;
            PyPhysicsWorld2D& operator=(const PyPhysicsWorld2D&) = delete;

            mge::Physics2DSettings& settings() { return m_physics.settings; }
            mge::PhysicsWorld2D& physics() { return m_physics; }
            const std::vector<Event>& events() const { return m_events; }

            void setSubsteps(int substeps) {
                if (substeps < 1) throw nb::value_error("PhysicsWorld2D: substeps must be >= 1");
                m_physics.settings.substeps = substeps;
            }
            void setUnit(float unit) {
                if (!(unit > 0.0f)) throw nb::value_error("PhysicsWorld2D: unit must be > 0");
                const mge::Physics2DSettings defaults;
                m_physics.settings.unit = unit;
                m_physics.settings.maxSpeed = defaults.maxSpeed * unit;
                m_physics.settings.restingSpeed = defaults.restingSpeed * unit;
            }

            void setTiles(const std::vector<std::vector<Tile2D>>& rows, const glm::vec2& tileSize) {
                if (!(tileSize.x > 0.0f) || !(tileSize.y > 0.0f)) {
                    throw nb::value_error("PhysicsWorld2D.set_tiles: tile_size must be > 0");
                }
                m_rows.clear();
                for (const std::vector<Tile2D>& row : rows) {
                    std::vector<mge::TileShape>& shapes = m_rows.emplace_back();
                    for (const Tile2D tile : row) shapes.push_back(shapeOf(tile));
                }
                m_ground.tileSize = tileSize;
            }

            void step(nb::handle world, float dt) {
                if (!(dt >= 0.0f)) throw nb::value_error("PhysicsWorld2D.step: dt must be >= 0");
                mge::Registry& registry = registryOf(world);
                m_colliders.syncFromRegistry(registry);
                m_physics.step(registry, m_colliders, &m_ground, dt);
                m_events.clear();
                for (const mge::TriggerEvent2D& event : m_colliders.stepTriggers()) {
                    if (event.type == mge::TriggerEvent2DType::Stay) continue;
                    m_events.push_back({PyEntity(event.trigger), PyEntity(event.other),
                                        event.type == mge::TriggerEvent2DType::Enter});
                }
            }

            std::optional<Hit> raycast(const glm::vec2& origin, const glm::vec2& direction, float maxDistance,
                                       std::uint32_t mask) const {
                const mge::Collision2DScene scene{&m_ground, &m_colliders, mask, mge::kNullEntity};
                const auto hit = mge::raycast2D(scene, origin, direction, maxDistance);
                if (!hit) return std::nullopt;
                Hit result{std::nullopt, hit->point, hit->normal, hit->distance};
                if (!hit->hitTile) result.entity = PyEntity(hit->entity);
                return result;
            }

            std::uint32_t addJoint(nb::handle world, const PyEntity& a, std::optional<PyEntity> b,
                                   const JointSettings2D& s) {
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
                case JointType2D::Weld:
                    id = m_physics.addWeldJoint(registry, bodyA, bodyB, common(mge::WeldJoint2DDesc{}));
                    break;
                case JointType2D::Revolute: {
                    auto joint = common(mge::RevoluteJoint2DDesc{});
                    joint.anchor = s.anchor;
                    joint.minAngle = s.minLimit.value_or(joint.minAngle);
                    joint.maxAngle = s.maxLimit.value_or(joint.maxAngle);
                    joint.motor = s.motor;
                    joint.motorSpeed = s.motorSpeed;
                    joint.maxMotorTorque = s.maxMotorTorque;
                    id = m_physics.addRevoluteJoint(registry, bodyA, bodyB, joint);
                    break;
                }
                case JointType2D::Distance: {
                    auto joint = common(mge::DistanceJoint2DDesc{});
                    joint.anchorA = s.anchor;
                    joint.anchorB = s.anchorB;
                    joint.minDistance = s.minLimit.value_or(joint.minDistance);
                    joint.maxDistance = s.maxLimit.value_or(joint.maxDistance);
                    joint.frequency = s.frequency;
                    joint.damping = s.damping;
                    id = m_physics.addDistanceJoint(registry, bodyA, bodyB, joint);
                    break;
                }
                }
                if (!id.valid()) {
                    throw nb::value_error("PhysicsWorld2D.add_joint: it needs two different entities with a "
                                          "Transform and a Collider2D that isn't a trigger");
                }
                return id.value;
            }

        private:
            static mge::Entity entityOf(mge::Registry& registry, const PyEntity& entity) {
                const mge::Entity e = idToEntity(entity.id);
                if (!registry.valid(e)) throw nb::key_error("PhysicsWorld2D.add_joint: no such entity");
                return e;
            }

            mge::CollisionWorld2D m_colliders;
            mge::PhysicsWorld2D m_physics;
            mge::TileCollisionMap m_ground; // Its shape() reads m_rows
            std::vector<std::vector<mge::TileShape>> m_rows;
            std::vector<Event> m_events;
        };

        mge::Collider2D polygonOf(const std::vector<glm::vec2>& corners) {
            mge::Collider2D collider = mge::Collider2D::polygon(corners);
            if (!collider.corners.valid()) {
                throw nb::value_error("Collider2D.polygon: the hull needs 3 to 8 corners and an area");
            }
            return collider;
        }

        mge::Collider2D placed(mge::Collider2D collider, bool rotates, bool isTrigger) {
            collider.rotates = rotates;
            collider.isTrigger = isTrigger;
            return collider;
        }

        void initBodies(nb::module_& m) {
            nb::enum_<mge::Shape2DType>(m, "Shape2D")
                .value("BOX", mge::Shape2DType::Box)
                .value("CIRCLE", mge::Shape2DType::Circle)
                .value("CAPSULE", mge::Shape2DType::Capsule)
                .value("POLYGON", mge::Shape2DType::Polygon);

            using Collider = mge::Collider2D;
            nb::class_<Collider>(m, "Collider2D",
                                 "A shape in the xy plane of its Transform, y down. A solid one without a "
                                 "RigidBody2D blocks bodies.")
                .def(nb::init<>(), "A box of 1 × 1 that doesn't rotate.")
                .def_static(
                    "box",
                    [](const glm::vec2& halfExtents, bool rotates, bool isTrigger) {
                        return placed(Collider::box(halfExtents), rotates, isTrigger);
                    },
                    nb::arg("half_extents"), nb::arg("rotates") = true, nb::arg("is_trigger") = false)
                .def_static(
                    "circle",
                    [](float radius, bool rotates, bool isTrigger) {
                        return placed(Collider::circle(radius), rotates, isTrigger);
                    },
                    nb::arg("radius"), nb::arg("rotates") = true, nb::arg("is_trigger") = false)
                .def_static(
                    "capsule",
                    [](float radius, float height, bool rotates, bool isTrigger) {
                        return placed(Collider::capsule(radius, height), rotates, isTrigger);
                    },
                    nb::arg("radius"), nb::arg("height"), nb::arg("rotates") = true,
                    nb::arg("is_trigger") = false, "Along local y; `height` includes both caps.")
                .def_static(
                    "polygon",
                    [](const std::vector<glm::vec2>& corners, bool rotates, bool isTrigger) {
                        return placed(polygonOf(corners), rotates, isTrigger);
                    },
                    nb::arg("corners"), nb::arg("rotates") = true, nb::arg("is_trigger") = false,
                    "The convex hull of the points, with 3 to 8 corners.")
                .def_ro("shape", &Collider::shape)
                .def_rw("offset", &Collider::offset, "From the Transform; it turns with it.")
                .def_rw("half_extents", &Collider::halfExtents, "Box")
                .def_rw("radius", &Collider::radius, "Circle and capsule")
                .def_rw("height", &Collider::height, "Capsule, with both caps")
                .def_prop_ro(
                    "corners",
                    [](const Collider& c) {
                        return std::vector<glm::vec2>(c.corners.points.begin(),
                                                      c.corners.points.begin() + c.corners.count);
                    },
                    "Polygon")
                .def_rw("layer", &Collider::layer, "Bits: the layers it is on.")
                .def_rw("mask", &Collider::mask, "Bits: the layers it interacts with.")
                .def_rw("is_trigger", &Collider::isTrigger,
                        "Stops nothing: see PhysicsWorld2D.trigger_events.")
                .def_rw("one_way", &Collider::oneWay, "Box: it only stops what comes from above.")
                .def_rw("enabled", &Collider::enabled)
                .def_rw("rotates", &Collider::rotates,
                        "Turned by contacts and by the Transform; False = always straight.");

            using Body = mge::RigidBody2D;
            const Body body;
            nb::class_<Body>(m, "RigidBody2D", "Makes PhysicsWorld2D move an entity with a Collider2D.")
                .def(
                    "__init__",
                    [](Body* self, float mass, const glm::vec2& velocity, float angularVelocity,
                       float friction, float restitution, float gravityScale, float linearDamping,
                       float angularDamping, bool canSleep) {
                        new (self) Body();
                        self->mass = mass;
                        self->velocity = velocity;
                        self->angularVelocity = angularVelocity;
                        self->friction = friction;
                        self->restitution = restitution;
                        self->gravityScale = gravityScale;
                        self->linearDamping = linearDamping;
                        self->angularDamping = angularDamping;
                        self->canSleep = canSleep;
                    },
                    nb::arg("mass") = body.mass, nb::arg("velocity") = body.velocity,
                    nb::arg("angular_velocity") = body.angularVelocity, nb::arg("friction") = body.friction,
                    nb::arg("restitution") = body.restitution, nb::arg("gravity_scale") = body.gravityScale,
                    nb::arg("linear_damping") = body.linearDamping,
                    nb::arg("angular_damping") = body.angularDamping, nb::arg("can_sleep") = body.canSleep)
                .def_rw("mass", &Body::mass,
                        "0 = nothing moves it but the game, through its Transform, and it pushes what is on "
                        "it.")
                .def_rw("velocity", &Body::velocity, "Of the center of mass.")
                .def_rw("angular_velocity", &Body::angularVelocity, "rad/s, clockwise on screen.")
                .def_rw("friction", &Body::friction)
                .def_rw("restitution", &Body::restitution)
                .def_rw("gravity_scale", &Body::gravityScale)
                .def_rw("linear_damping", &Body::linearDamping)
                .def_rw("angular_damping", &Body::angularDamping)
                .def_ro("grounded", &Body::grounded, "Resting on something after the last step.")
                .def_rw("can_sleep", &Body::canSleep)
                .def_ro("sleeping", &Body::sleeping, "At rest: it costs nothing until it is disturbed.")
                .def("wake", &Body::wake,
                     "Only after changes that aren't of the velocity or the Transform, such as "
                     "gravity_scale.")
                .def(
                    "apply_impulse",
                    [](Body& b, const glm::vec2& impulse, std::optional<glm::vec2> point,
                       const Collider* collider, const mge::Transform* transform) {
                        if (!point) {
                            b.applyImpulse(impulse);
                            return;
                        }
                        if (!collider || !transform) {
                            throw nb::value_error(
                                "apply_impulse: a point needs the body's collider and transform");
                        }
                        b.applyImpulse(impulse, *point, *collider, *transform);
                    },
                    nb::arg("impulse"), nb::arg("point") = nb::none(), nb::arg("collider") = nb::none(),
                    nb::arg("transform") = nb::none(),
                    "In mass × speed, through the center or, with the body's collider and transform, at a "
                    "point of the world.")
                .def("__repr__", [](const Body& b) {
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "RigidBody2D(mass=%.1f, vel=[%.1f, %.1f])",
                                  static_cast<double>(b.mass), static_cast<double>(b.velocity.x),
                                  static_cast<double>(b.velocity.y));
                    return std::string(buf);
                });
        }

        void initJoints(nb::module_& m) {
            nb::enum_<JointType2D>(m, "Joint2DType")
                .value("WELD", JointType2D::Weld)
                .value("REVOLUTE", JointType2D::Revolute, "Around anchor; limits in radians.")
                .value("DISTANCE", JointType2D::Distance,
                       "Between anchor (on a) and anchor_b (on b); by default the distance now.");

            using Joint = JointSettings2D;
            const Joint joint;
            nb::class_<Joint>(m, "Joint2DDesc")
                .def(
                    "__init__",
                    [](Joint* self, JointType2D type, const glm::vec2& anchor, const glm::vec2& anchorB,
                       std::optional<float> minLimit, std::optional<float> maxLimit, bool motor,
                       float motorSpeed, float maxMotorTorque, float breakForce, float frequency,
                       float damping, bool collideConnected) {
                        new (self) Joint{type,       anchor,    anchorB,    minLimit,
                                         maxLimit,   motor,     motorSpeed, maxMotorTorque,
                                         breakForce, frequency, damping,    collideConnected};
                    },
                    nb::arg("type") = joint.type, nb::arg("anchor") = joint.anchor,
                    nb::arg("anchor_b") = joint.anchorB, nb::arg("min_limit") = nb::none(),
                    nb::arg("max_limit") = nb::none(), nb::arg("motor") = joint.motor,
                    nb::arg("motor_speed") = joint.motorSpeed,
                    nb::arg("max_motor_torque") = joint.maxMotorTorque,
                    nb::arg("break_force") = joint.breakForce, nb::arg("frequency") = joint.frequency,
                    nb::arg("damping") = joint.damping, nb::arg("collide_connected") = joint.collideConnected,
                    "Anchors are in world space.")
                .def_rw("type", &Joint::type)
                .def_rw("anchor", &Joint::anchor)
                .def_rw("anchor_b", &Joint::anchorB)
                .def_rw("min_limit", &Joint::minLimit, nb::arg().none(), "None = the default of the type.")
                .def_rw("max_limit", &Joint::maxLimit, nb::arg().none(), "None = the default of the type.")
                .def_rw("motor", &Joint::motor, "Revolute.")
                .def_rw("motor_speed", &Joint::motorSpeed, "rad/s.")
                .def_rw("max_motor_torque", &Joint::maxMotorTorque)
                .def_rw("break_force", &Joint::breakForce, "0 = unbreakable.")
                .def_rw("frequency", &Joint::frequency, "Distance, in Hz: above 0 it is a spring.")
                .def_rw("damping", &Joint::damping, "Distance: 0 to 1.")
                .def_rw("collide_connected", &Joint::collideConnected,
                        "Whether the two bodies also collide with each other.");
        }

        void initWorld(nb::module_& m) {
            nb::enum_<Tile2D>(m, "Tile2D",
                              "Up and down: towards the right. The low and high ones are half as steep: two "
                              "tiles each.")
                .value("EMPTY", Tile2D::Empty)
                .value("SOLID", Tile2D::Solid)
                .value("ONE_WAY", Tile2D::OneWay, "It only stops what comes from above.")
                .value("SLOPE_UP", Tile2D::SlopeUp)
                .value("SLOPE_DOWN", Tile2D::SlopeDown)
                .value("SLOPE_UP_LOW", Tile2D::SlopeUpLow)
                .value("SLOPE_UP_HIGH", Tile2D::SlopeUpHigh)
                .value("SLOPE_DOWN_HIGH", Tile2D::SlopeDownHigh)
                .value("SLOPE_DOWN_LOW", Tile2D::SlopeDownLow);

            nb::class_<Hit>(m, "RaycastHit2D")
                .def_ro("entity", &Hit::entity, "None: a tile.")
                .def_ro("point", &Hit::point)
                .def_ro("normal", &Hit::normal)
                .def_ro("distance", &Hit::distance);
            nb::class_<Event>(m, "TriggerEvent2D")
                .def_ro("trigger", &Event::trigger)
                .def_ro("other", &Event::other)
                .def_ro("entered", &Event::entered, "False: it left.");

            using World = PyPhysicsWorld2D;
            const mge::Physics2DSettings settings;
            nb::class_<World>(m, "PhysicsWorld2D",
                              "Moves the entities with a RigidBody2D, a Collider2D and a Transform. Step it "
                              "from the Fixed phase; headless and deterministic.")
                .def(nb::init<const glm::vec2&, int, float>(), nb::arg("gravity") = settings.gravity,
                     nb::arg("substeps") = settings.substeps, nb::arg("unit") = settings.unit)
                .def_prop_rw(
                    "gravity", [](World& w) { return w.settings().gravity; },
                    [](World& w, const glm::vec2& gravity) { w.settings().gravity = gravity; })
                .def_prop_rw(
                    "substeps", [](World& w) { return w.settings().substeps; }, &World::setSubsteps,
                    "More for tall stacks and heavy loads on chains.")
                .def_prop_rw(
                    "unit", [](World& w) { return w.settings().unit; }, &World::setUnit,
                    "Size of a common body: 32 or so if the world is in pixels.")
                .def_prop_rw(
                    "sleep_velocity", [](World& w) { return w.settings().sleepVelocity; },
                    [](World& w, float velocity) { w.settings().sleepVelocity = velocity; },
                    "Bodies that for sleep_delay seconds go nowhere faster than this sleep. 0 = never.")
                .def_prop_rw(
                    "sleep_delay", [](World& w) { return w.settings().sleepDelay; },
                    [](World& w, float delay) { w.settings().sleepDelay = delay; })
                .def_prop_ro("sleeping_count", [](World& w) { return w.physics().sleepingCount(); })
                .def(
                    "set_tiles", &World::setTiles, nb::arg("rows"), nb::arg("tile_size") = glm::vec2(1.0f),
                    "Ground, as rows from the top. The first tile covers from the origin to tile_size; there "
                    "is nothing around them. [] removes them.")
                .def("step", &World::step, nb::arg("world"), nb::arg("dt"))
                .def("raycast", &World::raycast, nb::arg("origin"), nb::arg("direction"),
                     nb::arg("max_distance"), nb::arg("mask") = 0xFFFFFFFFu,
                     "The nearest solid shape or tile, where they were after the last step.")
                .def_prop_ro("trigger_events", &World::events,
                             "What entered or left a trigger in the last step.")
                .def("add_joint", &World::addJoint, nb::arg("world"), nb::arg("a"), nb::arg("b").none(),
                     nb::arg("desc"),
                     "Holds a and b together where they are now, or a to the world if b is None. Returns the "
                     "joint, an int.")
                .def("remove_joint",
                     [](World& w, std::uint32_t joint) { w.physics().removeJoint(mge::JointId{joint}); })
                .def(
                    "joint_exists",
                    [](World& w, std::uint32_t joint) { return w.physics().contains(mge::JointId{joint}); },
                    "False once it was removed, broke or lost one of its bodies.")
                .def(
                    "set_motor",
                    [](World& w, std::uint32_t joint, bool enabled, float speed) {
                        if (!w.physics().contains(mge::JointId{joint})) {
                            throw nb::key_error("PhysicsWorld2D.set_motor: no such joint");
                        }
                        w.physics().setMotor(mge::JointId{joint}, enabled, speed);
                    },
                    nb::arg("joint"), nb::arg("enabled"), nb::arg("speed") = 0.0f, "rad/s")
                .def(
                    "joint_angle",
                    [](World& w, std::uint32_t joint) { return w.physics().jointAngle(mge::JointId{joint}); },
                    "Radians that a revolute joint has turned since creation; 0 for the others.")
                .def_prop_ro("joint_count", [](World& w) { return w.physics().jointCount(); })
                .def_prop_ro(
                    "broken_joints",
                    [](World& w) {
                        std::vector<std::uint32_t> joints;
                        for (const mge::JointId joint : w.physics().brokenJoints()) {
                            joints.push_back(joint.value);
                        }
                        return joints;
                    },
                    "Those that broke in the last step.");
        }
    } // namespace

    void initPhysics2D(nb::module_& m) {
        initBodies(m);
        initJoints(m);
        initWorld(m);
    }

} // namespace mge::python
