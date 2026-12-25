// Navigation for Python (#383, headless): NavMesh, grid A* and flow fields, mirroring the C API's Nav
// functions.
#include "Common.h"

#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/NavMesh.h>

#include <nanobind/stl/vector.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        using Cell = std::pair<int, int>;

        // The costs row by row
        const float* gridCosts(int width, int height, const std::vector<float>& costs) {
            if (width <= 0 || height <= 0) throw nb::value_error("Grid: width and height must be > 0");
            if (costs.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
                throw nb::value_error("Grid: costs must hold width * height values (row-major)");
            return costs.data();
        }

        mge::GridCost gridCost(int width, int height, const std::vector<float>& costs) {
            // The callback runs while costs is alive (inside the call that received it)
            const float* data = gridCosts(width, height, costs);
            return [width, data](int x, int y) {
                return data[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                            static_cast<std::size_t>(x)];
            };
        }

        mge::GridPathOptions gridOptions(bool allowDiagonal, bool cutCorners, int maxExpanded) {
            mge::GridPathOptions options;
            options.allowDiagonal = allowDiagonal;
            options.cutCorners = cutCorners;
            options.maxExpanded = maxExpanded;
            return options;
        }
    } // namespace

    void initNav(nb::module_& m) {
        const mge::GridPathOptions gridDefaults;
        const mge::NavQueryOptions queryDefaults;

        nb::class_<mge::NavRaycastHit>(m, "NavRaycastHit")
            .def_ro("hit", &mge::NavRaycastHit::hit)
            .def_ro("fraction", &mge::NavRaycastHit::fraction)
            .def_ro("position", &mge::NavRaycastHit::position);

        nb::class_<mge::NavPath>(m, "NavPath")
            .def_ro("points", &mge::NavPath::points)
            .def_ro("links", &mge::NavPath::links, "Off-mesh link taken to reach each point, or -1.")
            .def_prop_ro("found", &mge::NavPath::found)
            .def_prop_ro("length", &mge::NavPath::length)
            .def("__len__", [](const mge::NavPath& p) { return p.points.size(); });

        nb::class_<mge::NavMesh>(m, "NavMesh")
            .def(
                "__init__",
                [](mge::NavMesh* self, const std::vector<glm::vec3>& positions,
                   const std::vector<std::uint32_t>& indices, float maxSlopeDegrees) {
                    if (positions.empty() || indices.size() < 3 || indices.size() % 3 != 0)
                        throw nb::value_error("NavMesh: positions and at least one triangle are required");
                    for (std::uint32_t index : indices)
                        if (index >= positions.size()) throw nb::index_error("NavMesh: index out of range");
                    mge::NavMeshBuildSettings settings;
                    if (maxSlopeDegrees > 0.0f) settings.maxSlopeDegrees = maxSlopeDegrees;
                    new (self) mge::NavMesh(mge::NavMesh::build(positions, indices, settings));
                },
                nb::arg("positions"), nb::arg("indices"), nb::arg("max_slope_degrees") = 45.0f,
                "Builds a navmesh from a triangle list (Y up, counter-clockwise front faces).")
            .def_prop_ro("triangle_count", &mge::NavMesh::triangleCount)
            .def_prop_ro("region_count", &mge::NavMesh::regionCount)
            .def(
                "add_link",
                [](mge::NavMesh& mesh, const glm::vec3& start, const glm::vec3& end, bool bidirectional,
                   float cost, std::uint32_t userId, float maxSnapDistance) {
                    mge::OffMeshLink link;
                    link.start = start;
                    link.end = end;
                    link.bidirectional = bidirectional;
                    link.cost = cost;
                    link.userId = userId;
                    return mesh.addOffMeshLink(link, maxSnapDistance);
                },
                nb::arg("start"), nb::arg("end"), nb::arg("bidirectional") = false, nb::arg("cost") = -1.0f,
                nb::arg("user_id") = 0u, nb::arg("max_snap_distance") = 1.0f,
                "Off-mesh link (jump, ladder, teleport); cost < 0 = straight-line distance. Returns its "
                "index, or -1 "
                "when an end is off the mesh.")
            .def(
                "find_path",
                [](const mge::NavMesh& mesh, const glm::vec3& start, const glm::vec3& end,
                   float maxSnapDistance, int maxExpanded, bool shortcut) {
                    mge::NavQueryOptions options;
                    options.maxSnapDistance = maxSnapDistance;
                    options.maxExpanded = maxExpanded;
                    options.shortcut = shortcut;
                    return mesh.findPath(start, end, options);
                },
                nb::arg("start"), nb::arg("end"),
                nb::arg("max_snap_distance") = queryDefaults.maxSnapDistance,
                nb::arg("max_expanded") = queryDefaults.maxExpanded,
                nb::arg("shortcut") = queryDefaults.shortcut)
            .def(
                "raycast",
                [](const mge::NavMesh& mesh, const glm::vec3& start, const glm::vec3& end,
                   float maxSnapDistance) { return mesh.raycast(start, end, maxSnapDistance); },
                nb::arg("start"), nb::arg("end"), nb::arg("max_snap_distance") = 1.0f,
                "Straight line over the surface; hit = it left the mesh (wall or drop) before end.")
            .def(
                "find_nearest",
                [](const mge::NavMesh& mesh, const glm::vec3& point,
                   float maxDistance) -> std::optional<glm::vec3> {
                    const mge::NavPoint nearest = mesh.findNearest(point, maxDistance);
                    if (!nearest.valid()) return std::nullopt;
                    return nearest.position;
                },
                nb::arg("point"), nb::arg("max_distance"),
                "Closest walkable point within max_distance, or None.");

        m.def(
            "find_grid_path",
            [](int width, int height, const std::vector<float>& costs, Cell start, Cell goal,
               bool allowDiagonal, bool cutCorners, int maxExpanded, bool uniformCost) {
                mge::GridPathOptions options = gridOptions(allowDiagonal, cutCorners, maxExpanded);
                options.uniformCost = uniformCost;
                const std::vector<glm::ivec2> cells =
                    mge::findGridPath({width, height}, {start.first, start.second}, {goal.first, goal.second},
                                      gridCosts(width, height, costs), options);
                std::vector<Cell> out;
                out.reserve(cells.size());
                for (const glm::ivec2& c : cells) out.emplace_back(c.x, c.y);
                return out;
            },
            nb::arg("width"), nb::arg("height"), nb::arg("costs"), nb::arg("start"), nb::arg("goal"),
            nb::arg("allow_diagonal") = gridDefaults.allowDiagonal,
            nb::arg("cut_corners") = gridDefaults.cutCorners,
            nb::arg("max_expanded") = gridDefaults.maxExpanded,
            nb::arg("uniform_cost") = gridDefaults.uniformCost,
            "A* on a grid of costs (row-major costs[y * width + x]; <= 0 blocked). Returns [(x, y), …] with "
            "start and goal, or [] when there is no path. uniform_cost: free cells all cost 1, whatever "
            "their "
            "cost; much faster around large obstacles (Jump Point Search).");

        nb::class_<mge::FlowField>(m, "FlowField")
            .def(
                "__init__",
                [](mge::FlowField* self, int width, int height, const std::vector<float>& costs,
                   const std::vector<Cell>& goals, bool allowDiagonal, bool cutCorners, int maxExpanded) {
                    if (goals.empty()) throw nb::value_error("FlowField: at least one goal is required");
                    std::vector<glm::ivec2> targets;
                    targets.reserve(goals.size());
                    for (const Cell& g : goals) targets.emplace_back(g.first, g.second);
                    new (self) mge::FlowField();
                    if (!self->build({width, height}, targets, gridCost(width, height, costs),
                                     gridOptions(allowDiagonal, cutCorners, maxExpanded))) {
                        self->~FlowField();
                        throw nb::value_error("FlowField: no goal is inside the grid and walkable");
                    }
                },
                nb::arg("width"), nb::arg("height"), nb::arg("costs"), nb::arg("goals"),
                nb::arg("allow_diagonal") = gridDefaults.allowDiagonal,
                nb::arg("cut_corners") = gridDefaults.cutCorners,
                nb::arg("max_expanded") = gridDefaults.maxExpanded,
                "Flow field towards the nearest goal, same cost grid as find_grid_path.")
            .def(
                "distance", [](const mge::FlowField& f, int x, int y) { return f.distance({x, y}); },
                nb::arg("x"), nb::arg("y"),
                "Path cost to the nearest goal; inf when blocked, outside or cut off.")
            .def(
                "next",
                [](const mge::FlowField& f, int x, int y) -> std::optional<Cell> {
                    const glm::ivec2 cell(x, y);
                    const glm::ivec2 next = f.next(cell);
                    if (next == cell) return std::nullopt;
                    return Cell{next.x, next.y};
                },
                nb::arg("x"), nb::arg("y"),
                "The next cell towards the goal, or None at a goal or when unreachable.")
            .def(
                "direction", [](const mge::FlowField& f, int x, int y) { return f.direction({x, y}); },
                nb::arg("x"), nb::arg("y"),
                "Unit direction towards the goal at a cell (0, 0 when unreachable).")
            .def(
                "sample", [](const mge::FlowField& f, float x, float y) { return f.sample({x, y}); },
                nb::arg("x"), nb::arg("y"), "Smooth direction at a position in cell units.");
    }

} // namespace mge::python
