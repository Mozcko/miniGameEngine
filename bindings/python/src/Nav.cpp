// Navigation for Python (#383, headless): NavMesh, grid A*, flow fields, large grids and volumes (#518),
// mirroring the C API's Nav functions.
#include "Common.h"

#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridHierarchy.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/NavMesh.h>
#include <mge/core/nav/NavVolume.h>

#include <nanobind/stl/tuple.h>
#include <nanobind/stl/vector.h>

#include <cstddef>
#include <cstdint>
#include <tuple>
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

        std::vector<Cell> cellsOf(const std::vector<glm::ivec2>& cells) {
            std::vector<Cell> out;
            out.reserve(cells.size());
            for (const glm::ivec2& c : cells) out.emplace_back(c.x, c.y);
            return out;
        }

        using Cell3 = std::tuple<int, int, int>;

        glm::ivec3 cell3(const Cell3& cell) {
            return {std::get<0>(cell), std::get<1>(cell), std::get<2>(cell)};
        }

        mge::NavVolumeSettings volumeSettings(const glm::ivec3& size, const glm::vec3& origin, float cellSize,
                                              float agentRadius) {
            if (glm::any(glm::lessThan(size, glm::ivec3(1))) ||
                glm::any(glm::greaterThan(size, glm::ivec3(1024))))
                throw nb::value_error("NavVolume: 1 to 1024 cells along each side");
            if (!(cellSize > 0.0f)) throw nb::value_error("NavVolume: cell_size must be more than 0");
            return {origin, cellSize, agentRadius};
        }

        void makeVolume(mge::NavVolume* self, const Cell3& size, const std::uint8_t* solid, std::size_t count,
                        const mge::NavVolumeSettings& settings) {
            const glm::vec<3, std::size_t> sides(cell3(size));
            if (count != 0 && count != sides.x * sides.y * sides.z)
                throw nb::value_error("NavVolume: solid must hold a value for each cell");
            mge::JobSystem jobs;
            const auto isSolid = [&](const glm::ivec3& cell) {
                const glm::vec<3, std::size_t> at(cell);
                return count != 0 && solid[(at.z * sides.y + at.y) * sides.x + at.x] != 0;
            };
            new (self) mge::NavVolume(cell3(size), isSolid, settings, &jobs);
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
                return cellsOf(mge::findGridPath({width, height}, {start.first, start.second},
                                                 {goal.first, goal.second}, gridCosts(width, height, costs),
                                                 options));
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

        const mge::GridHierarchyOptions mapDefaults;
        nb::class_<mge::GridHierarchy>(
            m, "GridHierarchy",
            "A large grid that many paths are searched on: 1024 x 1024 cells in a fraction of the time of "
            "find_grid_path. The paths are at most a few percent longer.")
            .def(
                "__init__",
                [](mge::GridHierarchy* self, int width, int height, const std::vector<float>& costs,
                   int chunkSize, bool allowDiagonal, bool cutCorners) {
                    gridCosts(width, height, costs);
                    mge::JobSystem jobs;
                    new (self) mge::GridHierarchy({width, height}, costs,
                                                  {chunkSize, allowDiagonal, cutCorners}, &jobs);
                },
                nb::arg("width"), nb::arg("height"), nb::arg("costs"),
                nb::arg("chunk_size") = mapDefaults.chunkSize,
                nb::arg("allow_diagonal") = mapDefaults.allowDiagonal,
                nb::arg("cut_corners") = mapDefaults.cutCorners,
                "costs: as for find_grid_path, but the free cells should cost 1 or more. chunk_size: 8 to "
                "64.")
            .def(
                "set_cost",
                [](mge::GridHierarchy& map, Cell cell, float cost) {
                    map.setCost({cell.first, cell.second}, cost);
                },
                nb::arg("cell"), nb::arg("cost"),
                "Something was built or torn down. Takes effect with the next update().")
            .def(
                "update", [](mge::GridHierarchy& map) { map.update(); },
                "Looks again at the chunks around the changes.")
            .def(
                "find_path",
                [](const mge::GridHierarchy& map, Cell start, Cell goal) {
                    return cellsOf(map.findPath({start.first, start.second}, {goal.first, goal.second}));
                },
                nb::arg("start"), nb::arg("goal"), "As find_grid_path: [(x, y), …], or [] without a way.")
            .def(
                "connected",
                [](const mge::GridHierarchy& map, Cell a, Cell b) {
                    return map.connected({a.first, a.second}, {b.first, b.second});
                },
                nb::arg("a"), nb::arg("b"), "Whether there is a way. Costs next to nothing.");

        const mge::NavVolumeSettings volumeDefaults;
        nb::class_<mge::NavVolume>(
            m, "NavVolume",
            "The free space of a box of cells, for what flies or swims. Outside of the "
            "box all is solid.")
            .def(
                "__init__",
                [](mge::NavVolume* self, const Cell3& size, nb::bytes solid, const glm::vec3& origin,
                   float cellSize, float agentRadius) {
                    const auto settings = volumeSettings(cell3(size), origin, cellSize, agentRadius);
                    makeVolume(self, size, static_cast<const std::uint8_t*>(solid.data()), solid.size(),
                               settings);
                },
                nb::arg("size"), nb::arg("solid") = nb::bytes("", 0), nb::arg("origin") = glm::vec3(0.0f),
                nb::arg("cell_size") = volumeDefaults.cellSize,
                nb::arg("agent_radius") = volumeDefaults.agentRadius,
                "size: 1 to 1024 cells along each side. solid[(z * size_y + y) * size_x + x]: not 0 where a "
                "cell "
                "is solid, as bytes (numpy: array.tobytes()) or a list; without it all is free. Agents stay "
                "agent_radius away from what is solid.")
            .def(
                "__init__",
                [](mge::NavVolume* self, const Cell3& size, const std::vector<std::uint8_t>& solid,
                   const glm::vec3& origin, float cellSize, float agentRadius) {
                    const auto settings = volumeSettings(cell3(size), origin, cellSize, agentRadius);
                    makeVolume(self, size, solid.data(), solid.size(), settings);
                },
                nb::arg("size"), nb::arg("solid"), nb::arg("origin") = glm::vec3(0.0f),
                nb::arg("cell_size") = volumeDefaults.cellSize,
                nb::arg("agent_radius") = volumeDefaults.agentRadius)
            .def_static(
                "from_triangles",
                [](const Cell3& size, const std::vector<glm::vec3>& positions,
                   const std::vector<std::uint32_t>& indices, const glm::vec3& origin, float cellSize,
                   float agentRadius) {
                    const auto settings = volumeSettings(cell3(size), origin, cellSize, agentRadius);
                    for (std::uint32_t index : indices)
                        if (index >= positions.size()) throw nb::index_error("NavVolume: index out of range");
                    mge::JobSystem jobs;
                    return mge::NavVolume::fromTriangles(cell3(size), positions, indices, settings, &jobs);
                },
                nb::arg("size"), nb::arg("positions"), nb::arg("indices"),
                nb::arg("origin") = glm::vec3(0.0f), nb::arg("cell_size") = volumeDefaults.cellSize,
                nb::arg("agent_radius") = volumeDefaults.agentRadius,
                "The cells that the triangles touch are solid.")
            .def(
                "set_solid",
                [](mge::NavVolume& volume, const Cell3& cell, bool solid) {
                    volume.setSolid(cell3(cell), solid);
                },
                nb::arg("cell"), nb::arg("solid"), "Takes effect with the next update().")
            .def(
                "update", [](mge::NavVolume& volume) { volume.update(); },
                "Looks again at the parts around the changes.")
            .def("is_free", &mge::NavVolume::isFree, nb::arg("point"), "Whether an agent can be there.")
            .def(
                "find_path",
                [](const mge::NavVolume& volume, const glm::vec3& start, const glm::vec3& end,
                   float maxSnapDistance, int maxExpanded, bool shortcut) {
                    mge::NavQueryOptions options;
                    options.maxSnapDistance = maxSnapDistance;
                    options.maxExpanded = maxExpanded;
                    options.shortcut = shortcut;
                    return volume.findPath(start, end, options);
                },
                nb::arg("start"), nb::arg("end"),
                nb::arg("max_snap_distance") = queryDefaults.maxSnapDistance,
                nb::arg("max_expanded") = queryDefaults.maxExpanded,
                nb::arg("shortcut") = queryDefaults.shortcut, "As NavMesh.find_path.")
            .def("raycast", &mge::NavVolume::raycast, nb::arg("start"), nb::arg("end"),
                 "A straight flight; hit = something is in the way.");
    }

} // namespace mge::python
