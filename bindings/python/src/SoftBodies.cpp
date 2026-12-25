// Ropes and cloths for Python (#512, headless), mirroring the C API's soft body functions
#include "Common.h"
#include "Ecs.h"

#include <mge/physics/SoftBody.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        void pin(mge::SoftBody& soft, std::uint32_t particle, nb::handle world, std::optional<PyEntity> to) {
            if (particle >= soft.positions.size()) throw nb::index_error("SoftBody.pin: no such particle");
            if (!to) {
                soft.pin(particle);
                return;
            }
            if (world.is_none()) throw nb::value_error("SoftBody.pin: an entity needs its world");
            mge::Registry& registry = registryOf(world);
            const mge::Entity entity = to->toEngine();
            if (!registry.valid(entity) || !registry.has<mge::Transform>(entity)) {
                throw nb::value_error("SoftBody.pin: the entity to pin to needs a Transform");
            }
            soft.pin(particle, registry, entity);
        }

        mge::SoftBody rope(const glm::vec3& from, const glm::vec3& to, int particles, float length,
                           float radius, float mass) {
            if (particles < 2) throw nb::value_error("SoftBody.rope: it needs 2 particles or more");
            return mge::SoftBody::rope(from, to, particles, length, radius, mass);
        }

        mge::SoftBody cloth(const glm::vec3& corner, const glm::vec3& right, const glm::vec3& down,
                            int columns, int rows, float mass) {
            if (columns < 2 || rows < 2) {
                throw nb::value_error("SoftBody.cloth: it needs 2 columns and rows or more");
            }
            return mge::SoftBody::cloth(corner, right, down, columns, rows, mass);
        }
    } // namespace

    void initSoftBodies(nb::module_& m) {
        using Soft = mge::SoftBody;
        nb::class_<Soft>(
            m, "SoftBody",
            "Component: a rope, or a cloth, that PhysicsWorld.step moves. A grid of particles in "
            "world space, one row for a rope, so its entity needs no Transform. It collides with "
            "voxels, rigid bodies and characters but doesn't push them.")
            .def_static("rope", &rope, nb::arg("start"), nb::arg("end"), nb::arg("particles"),
                        nb::arg("length") = 0.0f, nb::arg("radius") = 0.03f, nb::arg("mass") = 1.0f,
                        "length 0 = the distance between its ends; if longer it hangs down. It needs pins to "
                        "stay up.")
            .def_static("cloth", &cloth, nb::arg("corner"), nb::arg("right"), nb::arg("down"),
                        nb::arg("columns"), nb::arg("rows"), nb::arg("mass") = 1.0f,
                        "A rectangle from its corner (0, 0) along right, with `columns` particles, and along "
                        "down.")
            .def_ro("columns", &Soft::columns)
            .def_ro("rows", &Soft::rows, "1 = a rope.")
            .def("particle", &Soft::particle, nb::arg("column"), nb::arg("row") = 0,
                 "Its index: row * columns + column.")
            .def(
                "pin", &pin, nb::arg("particle"), nb::arg("world") = nb::none(),
                nb::arg("entity") = nb::none(),
                "Holds a particle where it is now: to an entity with a Transform, that it follows, or to the "
                "world.")
            .def("unpin", &Soft::unpin, nb::arg("particle"))
            .def("pinned", &Soft::pinned, nb::arg("particle"))
            .def("wake", &Soft::wake)
            .def("shift", &Soft::shift, nb::arg("offset"),
                 "All of it at once, with its pins to the world: teleports.")
            .def_prop_rw(
                "positions", [](const Soft& soft) { return soft.positions; },
                [](Soft& soft, const std::vector<glm::vec3>& positions) {
                    if (positions.size() != soft.positions.size()) {
                        throw nb::value_error("SoftBody.positions: it needs one per particle");
                    }
                    soft.positions = positions;
                    soft.wake();
                },
                "A copy: to move particles, assign the list again.")
            .def_rw("radius", &Soft::radius, "Half the thickness.")
            .def_rw("mass", &Soft::mass, "kg, of the whole.")
            .def_rw("friction", &Soft::friction)
            .def_rw("gravity_scale", &Soft::gravityScale)
            .def_rw("damping", &Soft::damping, "Speed that it loses, 1/s.")
            .def_rw("drag", &Soft::drag, "How much air slows it down and PhysicsWorld.wind pushes it.")
            .def_rw("stretch", &Soft::stretch,
                    "Rope: share that it gets longer per N. Cloth: per N on each metre.")
            .def_rw("shear", &Soft::shear,
                    "Cloth: how much its squares give into rhombs, m/N. More = softer folds.")
            .def_rw("stiffness", &Soft::stiffness,
                    "Against bending. Rope: N·m² (1 = a hose), cloth: N·m (0.01 = canvas).")
            .def_rw("can_sleep", &Soft::canSleep)
            .def_ro("sleeping", &Soft::sleeping);
    }

} // namespace mge::python
