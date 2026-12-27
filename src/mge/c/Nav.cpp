// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/core/Jobs.h>
#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridHierarchy.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/NavMesh.h>
#include <mge/core/nav/NavVolume.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

struct mge_navmesh {
    mge::NavMesh mesh;
};

const mge::NavMesh& mge::c_impl::navMeshOf(const mge_navmesh& mesh) {
    return mesh.mesh;
}

struct mge_flow_field {
    mge::FlowField field;
};

struct mge_grid_hierarchy {
    mge::GridHierarchy map;
};

struct mge_nav_volume {
    mge::NavVolume volume;
};

namespace {

    // Copies the caller's extensible struct over the defaults (an older, smaller struct keeps the newer
    // fields' defaults). False when struct_size is too small to hold even the size field.
    template <typename T> bool readOptions(const T* in, T& out, const char* name) {
        if (!in) return true;
        if (in->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, in, std::min(in->struct_size, sizeof(T)));
        out.struct_size = sizeof(T);
        return true;
    }

    glm::vec3 vec3Of(const float* v) {
        return {v[0], v[1], v[2]};
    }

    mge::GridPathOptions gridOptions(const mge_grid_path_options& options) {
        mge::GridPathOptions out;
        out.allowDiagonal = options.allow_diagonal;
        out.cutCorners = options.cut_corners;
        out.maxExpanded = options.max_expanded;
        out.uniformCost = options.uniform_cost;
        return out;
    }

    bool validGrid(int32_t width, int32_t height, const float* costs) {
        if (width <= 0 || height <= 0 || !costs) {
            mge::c_impl::setLastError("Grid: width and height must be > 0 and costs not NULL");
            return false;
        }
        return true;
    }

    mge::GridCost gridCost(int32_t width, const float* costs) {
        return [width, costs](int x, int y) {
            return costs[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                         static_cast<std::size_t>(x)];
        };
    }

    int32_t countOf(std::size_t n) {
        return static_cast<int32_t>(std::min<std::size_t>(n, std::numeric_limits<int32_t>::max()));
    }

    mge::NavQueryOptions queryOptions(const mge_nav_query_options& options) {
        mge::NavQueryOptions out;
        out.maxSnapDistance = options.max_snap_distance;
        out.maxExpanded = options.max_expanded;
        out.shortcut = options.shortcut;
        return out;
    }

    void writeVec3(const glm::vec3& from, float* to) {
        to[0] = from.x;
        to[1] = from.y;
        to[2] = from.z;
    }

    int32_t writeCells(const std::vector<glm::ivec2>& cells, int32_t* out, std::size_t capacity) {
        const std::size_t written = std::min(capacity, cells.size());
        for (std::size_t i = 0; i < written; ++i) {
            out[i * 2 + 0] = cells[i].x;
            out[i * 2 + 1] = cells[i].y;
        }
        return countOf(cells.size());
    }

    // Threads for the time of a large build: there is no app here whose jobs could be used
    std::unique_ptr<mge::JobSystem> jobsFor(std::size_t cells) {
        constexpr std::size_t kLarge = std::size_t{256} * 256;
        return cells >= kLarge ? std::make_unique<mge::JobSystem>() : nullptr;
    }

    bool readSettings(const mge_nav_volume_settings* settings, glm::ivec3 size, mge::NavVolumeSettings& out) {
        mge_nav_volume_settings local;
        mge_nav_volume_settings_default(&local);
        if (!readOptions(settings, local, "mge_nav_volume_settings")) return false;
        out.origin = vec3Of(local.origin);
        out.cellSize = local.cell_size;
        out.agentRadius = local.agent_radius;
        if (glm::any(glm::lessThan(size, glm::ivec3(1))) ||
            glm::any(glm::greaterThan(size, glm::ivec3(1024))) || !(local.cell_size > 0.0f)) {
            mge::c_impl::setLastError("Nav volume: 1 to 1024 cells along each side and a cell_size > 0");
            return false;
        }
        return true;
    }

} // namespace

extern "C" {

MGE_C_API void mge_nav_query_options_default(mge_nav_query_options* options) {
    if (!options) return;
    const mge::NavQueryOptions defaults;
    options->struct_size = sizeof(mge_nav_query_options);
    options->max_snap_distance = defaults.maxSnapDistance;
    options->max_expanded = defaults.maxExpanded;
    options->shortcut = defaults.shortcut;
}

MGE_C_API void mge_grid_path_options_default(mge_grid_path_options* options) {
    if (!options) return;
    const mge::GridPathOptions defaults;
    options->struct_size = sizeof(mge_grid_path_options);
    options->allow_diagonal = defaults.allowDiagonal;
    options->cut_corners = defaults.cutCorners;
    options->max_expanded = defaults.maxExpanded;
    options->uniform_cost = defaults.uniformCost;
}

MGE_C_API mge_navmesh* mge_navmesh_build(const float* positions, size_t vertex_count, const uint32_t* indices,
                                         size_t index_count, float max_slope_degrees) {
    if (!positions || !indices || vertex_count == 0 || index_count < 3) {
        mge::c_impl::setLastError("mge_navmesh_build: positions and at least one triangle are required");
        return nullptr;
    }
    std::vector<glm::vec3> points(vertex_count);
    for (std::size_t i = 0; i < vertex_count; ++i) points[i] = vec3Of(positions + i * 3);
    const std::vector<std::uint32_t> triangles(indices, indices + index_count);
    mge::NavMeshBuildSettings settings;
    if (max_slope_degrees > 0.0f) settings.maxSlopeDegrees = max_slope_degrees;
    auto* out = new mge_navmesh{mge::NavMesh::build(points, triangles, settings)};
    return out;
}

MGE_C_API void mge_navmesh_destroy(mge_navmesh* mesh) {
    delete mesh;
}

MGE_C_API int32_t mge_navmesh_triangle_count(const mge_navmesh* mesh) {
    return mesh ? mesh->mesh.triangleCount() : 0;
}

MGE_C_API int32_t mge_navmesh_region_count(const mge_navmesh* mesh) {
    return mesh ? mesh->mesh.regionCount() : 0;
}

MGE_C_API int32_t mge_navmesh_add_link(mge_navmesh* mesh, const float start[3], const float end[3],
                                       bool bidirectional, float cost, uint32_t user_id,
                                       float max_snap_distance) {
    if (!mesh || !start || !end) {
        mge::c_impl::setLastError("mge_navmesh_add_link: mesh, start and end are required");
        return -1;
    }
    mge::OffMeshLink link;
    link.start = vec3Of(start);
    link.end = vec3Of(end);
    link.bidirectional = bidirectional;
    link.cost = cost;
    link.userId = user_id;
    return mesh->mesh.addOffMeshLink(link, max_snap_distance);
}

MGE_C_API int32_t mge_navmesh_find_path(const mge_navmesh* mesh, const float start[3], const float end[3],
                                        const mge_nav_query_options* options, float* out_points,
                                        int32_t* out_links, size_t capacity) {
    if (!mesh || !start || !end || (capacity > 0 && !out_points)) {
        mge::c_impl::setLastError("mge_navmesh_find_path: mesh, start, end and out_points are required");
        return -1;
    }
    mge_nav_query_options local;
    mge_nav_query_options_default(&local);
    if (!readOptions(options, local, "mge_nav_query_options")) return -1;
    const mge::NavPath path = mesh->mesh.findPath(vec3Of(start), vec3Of(end), queryOptions(local));
    const std::size_t written = std::min(capacity, path.points.size());
    for (std::size_t i = 0; i < written; ++i) {
        writeVec3(path.points[i], out_points + i * 3);
        if (out_links) out_links[i] = path.links[i];
    }
    return countOf(path.points.size());
}

MGE_C_API bool mge_navmesh_raycast(const mge_navmesh* mesh, const float start[3], const float end[3],
                                   float max_snap_distance, float* out_fraction, float out_position[3]) {
    if (!mesh || !start || !end) return false;
    const mge::NavRaycastHit hit = mesh->mesh.raycast(vec3Of(start), vec3Of(end), max_snap_distance);
    if (out_fraction) *out_fraction = hit.fraction;
    if (out_position) writeVec3(hit.position, out_position);
    return hit.hit;
}

MGE_C_API bool mge_navmesh_find_nearest(const mge_navmesh* mesh, const float point[3], float max_distance,
                                        float out_position[3]) {
    if (!mesh || !point) return false;
    const mge::NavPoint nearest = mesh->mesh.findNearest(vec3Of(point), max_distance);
    if (!nearest.valid()) return false;
    if (out_position) writeVec3(nearest.position, out_position);
    return true;
}

MGE_C_API int32_t mge_grid_find_path(int32_t width, int32_t height, const float* costs, int32_t start_x,
                                     int32_t start_y, int32_t goal_x, int32_t goal_y,
                                     const mge_grid_path_options* options, int32_t* out_cells,
                                     size_t capacity) {
    if (!validGrid(width, height, costs)) return -1;
    if (capacity > 0 && !out_cells) {
        mge::c_impl::setLastError("mge_grid_find_path: out_cells is NULL");
        return -1;
    }
    mge_grid_path_options local;
    mge_grid_path_options_default(&local);
    if (!readOptions(options, local, "mge_grid_path_options")) return -1;
    const std::vector<glm::ivec2> cells =
        mge::findGridPath({width, height}, {start_x, start_y}, {goal_x, goal_y}, costs, gridOptions(local));
    return writeCells(cells, out_cells, capacity);
}

MGE_C_API mge_flow_field* mge_flow_field_build(int32_t width, int32_t height, const float* costs,
                                               const int32_t* goals, size_t goal_count,
                                               const mge_grid_path_options* options) {
    if (!validGrid(width, height, costs)) return nullptr;
    if (!goals || goal_count == 0) {
        mge::c_impl::setLastError("mge_flow_field_build: at least one goal is required");
        return nullptr;
    }
    mge_grid_path_options local;
    mge_grid_path_options_default(&local);
    if (!readOptions(options, local, "mge_grid_path_options")) return nullptr;
    std::vector<glm::ivec2> targets(goal_count);
    for (std::size_t i = 0; i < goal_count; ++i) targets[i] = {goals[i * 2], goals[i * 2 + 1]};
    auto field = std::make_unique<mge_flow_field>();
    if (!field->field.build({width, height}, targets, gridCost(width, costs), gridOptions(local))) {
        mge::c_impl::setLastError("mge_flow_field_build: no goal is inside the grid and walkable");
        return nullptr;
    }
    return field.release();
}

MGE_C_API void mge_flow_field_destroy(mge_flow_field* field) {
    delete field;
}

MGE_C_API float mge_flow_field_distance(const mge_flow_field* field, int32_t x, int32_t y) {
    if (!field) return mge::FlowField::kUnreachable;
    return field->field.distance({x, y});
}

MGE_C_API bool mge_flow_field_next(const mge_flow_field* field, int32_t x, int32_t y, int32_t* out_x,
                                   int32_t* out_y) {
    if (!field) return false;
    const glm::ivec2 cell(x, y);
    const glm::ivec2 next = field->field.next(cell);
    if (out_x) *out_x = next.x;
    if (out_y) *out_y = next.y;
    return next != cell;
}

MGE_C_API void mge_flow_field_direction(const mge_flow_field* field, int32_t x, int32_t y, float* out_dx,
                                        float* out_dy) {
    const glm::vec2 d = field ? field->field.direction({x, y}) : glm::vec2(0.0f);
    if (out_dx) *out_dx = d.x;
    if (out_dy) *out_dy = d.y;
}

MGE_C_API void mge_flow_field_sample(const mge_flow_field* field, float x, float y, float* out_dx,
                                     float* out_dy) {
    const glm::vec2 d = field ? field->field.sample({x, y}) : glm::vec2(0.0f);
    if (out_dx) *out_dx = d.x;
    if (out_dy) *out_dy = d.y;
}

MGE_C_API void mge_grid_hierarchy_options_default(mge_grid_hierarchy_options* options) {
    if (!options) return;
    const mge::GridHierarchyOptions defaults;
    options->struct_size = sizeof(mge_grid_hierarchy_options);
    options->chunk_size = defaults.chunkSize;
    options->allow_diagonal = defaults.allowDiagonal;
    options->cut_corners = defaults.cutCorners;
}

MGE_C_API mge_grid_hierarchy* mge_grid_hierarchy_create(int32_t width, int32_t height, const float* costs,
                                                        const mge_grid_hierarchy_options* options) {
    if (!validGrid(width, height, costs)) return nullptr;
    mge_grid_hierarchy_options local;
    mge_grid_hierarchy_options_default(&local);
    if (!readOptions(options, local, "mge_grid_hierarchy_options")) return nullptr;
    const std::size_t cells = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const auto jobs = jobsFor(cells);
    return new mge_grid_hierarchy{
        mge::GridHierarchy({width, height}, std::vector<float>(costs, costs + cells),
                           {local.chunk_size, local.allow_diagonal, local.cut_corners}, jobs.get())};
}

MGE_C_API void mge_grid_hierarchy_destroy(mge_grid_hierarchy* map) {
    delete map;
}

MGE_C_API void mge_grid_hierarchy_set_cost(mge_grid_hierarchy* map, int32_t x, int32_t y, float cost) {
    if (map) map->map.setCost({x, y}, cost);
}

MGE_C_API void mge_grid_hierarchy_update(mge_grid_hierarchy* map) {
    if (map) map->map.update();
}

MGE_C_API int32_t mge_grid_hierarchy_find_path(const mge_grid_hierarchy* map, int32_t start_x,
                                               int32_t start_y, int32_t goal_x, int32_t goal_y,
                                               int32_t* out_cells, size_t capacity) {
    if (!map || (capacity > 0 && !out_cells)) {
        mge::c_impl::setLastError("mge_grid_hierarchy_find_path: map and out_cells are required");
        return -1;
    }
    return writeCells(map->map.findPath({start_x, start_y}, {goal_x, goal_y}), out_cells, capacity);
}

MGE_C_API bool mge_grid_hierarchy_connected(const mge_grid_hierarchy* map, int32_t ax, int32_t ay, int32_t bx,
                                            int32_t by) {
    return map && map->map.connected({ax, ay}, {bx, by});
}

MGE_C_API void mge_nav_volume_settings_default(mge_nav_volume_settings* settings) {
    if (!settings) return;
    const mge::NavVolumeSettings defaults;
    settings->struct_size = sizeof(mge_nav_volume_settings);
    writeVec3(defaults.origin, settings->origin);
    settings->cell_size = defaults.cellSize;
    settings->agent_radius = defaults.agentRadius;
}

MGE_C_API mge_nav_volume* mge_nav_volume_create(int32_t size_x, int32_t size_y, int32_t size_z,
                                                const uint8_t* solid,
                                                const mge_nav_volume_settings* settings) {
    const glm::ivec3 size(size_x, size_y, size_z);
    mge::NavVolumeSettings local;
    if (!readSettings(settings, size, local)) return nullptr;
    const glm::vec<3, std::size_t> sides(size);
    const auto jobs = jobsFor(sides.x * sides.y * sides.z);
    const auto isSolid = [&](const glm::ivec3& cell) {
        const glm::vec<3, std::size_t> at(cell);
        return solid && solid[(at.z * sides.y + at.y) * sides.x + at.x] != 0;
    };
    return new mge_nav_volume{mge::NavVolume(size, isSolid, local, jobs.get())};
}

MGE_C_API mge_nav_volume* mge_nav_volume_create_from_triangles(int32_t size_x, int32_t size_y, int32_t size_z,
                                                               const float* positions, size_t vertex_count,
                                                               const uint32_t* indices, size_t index_count,
                                                               const mge_nav_volume_settings* settings) {
    const glm::ivec3 size(size_x, size_y, size_z);
    mge::NavVolumeSettings local;
    if (!readSettings(settings, size, local)) return nullptr;
    if ((vertex_count > 0 && !positions) || (index_count > 0 && !indices)) {
        mge::c_impl::setLastError("mge_nav_volume_create_from_triangles: positions or indices are NULL");
        return nullptr;
    }
    std::vector<glm::vec3> points(vertex_count);
    for (std::size_t i = 0; i < vertex_count; ++i) points[i] = vec3Of(positions + i * 3);
    const glm::vec<3, std::size_t> sides(size);
    const auto jobs = jobsFor(sides.x * sides.y * sides.z);
    std::vector<std::uint32_t> triangles;
    if (index_count > 0) triangles.assign(indices, indices + index_count);
    return new mge_nav_volume{mge::NavVolume::fromTriangles(size, points, triangles, local, jobs.get())};
}

MGE_C_API void mge_nav_volume_destroy(mge_nav_volume* volume) {
    delete volume;
}

MGE_C_API void mge_nav_volume_set_solid(mge_nav_volume* volume, int32_t x, int32_t y, int32_t z, bool solid) {
    if (volume) volume->volume.setSolid({x, y, z}, solid);
}

MGE_C_API void mge_nav_volume_update(mge_nav_volume* volume) {
    if (volume) volume->volume.update();
}

MGE_C_API bool mge_nav_volume_is_free(const mge_nav_volume* volume, const float point[3]) {
    return volume && point && volume->volume.isFree(vec3Of(point));
}

MGE_C_API int32_t mge_nav_volume_find_path(const mge_nav_volume* volume, const float start[3],
                                           const float end[3], const mge_nav_query_options* options,
                                           float* out_points, size_t capacity) {
    if (!volume || !start || !end || (capacity > 0 && !out_points)) {
        mge::c_impl::setLastError("mge_nav_volume_find_path: volume, start, end and out_points are required");
        return -1;
    }
    mge_nav_query_options local;
    mge_nav_query_options_default(&local);
    if (!readOptions(options, local, "mge_nav_query_options")) return -1;
    const mge::NavPath path = volume->volume.findPath(vec3Of(start), vec3Of(end), queryOptions(local));
    const std::size_t written = std::min(capacity, path.points.size());
    for (std::size_t i = 0; i < written; ++i) writeVec3(path.points[i], out_points + i * 3);
    return countOf(path.points.size());
}

MGE_C_API bool mge_nav_volume_raycast(const mge_nav_volume* volume, const float start[3], const float end[3],
                                      float* out_fraction, float out_position[3]) {
    if (!volume || !start || !end) return false;
    const mge::NavRaycastHit hit = volume->volume.raycast(vec3Of(start), vec3Of(end));
    if (out_fraction) *out_fraction = hit.fraction;
    if (out_position) writeVec3(hit.position, out_position);
    return hit.hit;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
