// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/NavMesh.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

struct mge_navmesh {
    mge::NavMesh mesh;
};

struct mge_flow_field {
    mge::FlowField field;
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
    mge::NavQueryOptions query;
    query.maxSnapDistance = local.max_snap_distance;
    query.maxExpanded = local.max_expanded;
    query.shortcut = local.shortcut;
    const mge::NavPath path = mesh->mesh.findPath(vec3Of(start), vec3Of(end), query);
    const std::size_t written = std::min(capacity, path.points.size());
    for (std::size_t i = 0; i < written; ++i) {
        out_points[i * 3 + 0] = path.points[i].x;
        out_points[i * 3 + 1] = path.points[i].y;
        out_points[i * 3 + 2] = path.points[i].z;
        if (out_links) out_links[i] = path.links[i];
    }
    return countOf(path.points.size());
}

MGE_C_API bool mge_navmesh_raycast(const mge_navmesh* mesh, const float start[3], const float end[3],
                                   float max_snap_distance, float* out_fraction, float out_position[3]) {
    if (!mesh || !start || !end) return false;
    const mge::NavRaycastHit hit = mesh->mesh.raycast(vec3Of(start), vec3Of(end), max_snap_distance);
    if (out_fraction) *out_fraction = hit.fraction;
    if (out_position) {
        out_position[0] = hit.position.x;
        out_position[1] = hit.position.y;
        out_position[2] = hit.position.z;
    }
    return hit.hit;
}

MGE_C_API bool mge_navmesh_find_nearest(const mge_navmesh* mesh, const float point[3], float max_distance,
                                        float out_position[3]) {
    if (!mesh || !point) return false;
    const mge::NavPoint nearest = mesh->mesh.findNearest(vec3Of(point), max_distance);
    if (!nearest.valid()) return false;
    if (out_position) {
        out_position[0] = nearest.position.x;
        out_position[1] = nearest.position.y;
        out_position[2] = nearest.position.z;
    }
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
    const std::size_t written = std::min(capacity, cells.size());
    for (std::size_t i = 0; i < written; ++i) {
        out_cells[i * 2 + 0] = cells[i].x;
        out_cells[i * 2 + 1] = cells[i].y;
    }
    return countOf(cells.size());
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

} // extern "C"
// NOLINTEND(readability-identifier-naming)
