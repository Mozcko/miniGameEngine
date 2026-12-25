// The engine's own rigid bodies for Python (#507, headless), mirroring the C API's Physics functions
#include "Common.h"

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

        void stepPhysics(mge::PhysicsWorld& physics, nb::handle world, float dt, nb::handle voxels) {
            if (!(dt >= 0.0f)) throw nb::value_error("PhysicsWorld.step: dt must be >= 0");
            physics.setVoxels(voxels.is_none() ? mge::SolidQuery{} : solidQueryOf(voxels));
            physics.step(registryOf(world), dt);
            physics.setVoxels({}); // Nothing keeps `voxels` after the call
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
            .def("__repr__", [](const mge::RigidBody& rb) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "RigidBody(mass=%.1f, vel=[%.1f, %.1f, %.1f])",
                              static_cast<double>(rb.mass), static_cast<double>(rb.velocity.x),
                              static_cast<double>(rb.velocity.y), static_cast<double>(rb.velocity.z));
                return std::string(buf);
            });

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
            .def("step", &stepPhysics, nb::arg("world"), nb::arg("dt"), nb::arg("voxels") = nb::none(),
                 "Bodies also collide with the solid blocks of `voxels` (a VoxelWorld).");
    }

} // namespace mge::python
