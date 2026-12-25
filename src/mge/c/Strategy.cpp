// NOLINTBEGIN(readability-identifier-naming)
// C API: strategy toolkit (#517)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/Json.h>
#include <mge/gameplay/FogOfWar.h>
#include <mge/gameplay/GroupOrders.h>
#include <mge/gameplay/Selection.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct mge_fog {
    mge::FogOfWar fog;
    std::array<mge::FogPicture, mge::FogOfWar::kMaxTeams> pictures;
    std::string saved;
};
struct mge_selection {
    mge::Selection selection;
};
struct mge_group_orders {
    mge::GroupOrders orders;
};

namespace {
    static_assert(MGE_FOG_TEAMS == mge::FogOfWar::kMaxTeams);

    // MGE_FOG_WALL is infinite for the engine
    float heightOf(float height) {
        return height >= MGE_FOG_WALL ? mge::FogOfWar::kWall : height;
    }
    mge::FogViewer viewerOf(const mge_fog_viewer& how) {
        return {how.radius, how.team, heightOf(how.eye_height)};
    }
    mge::NavGridMapping mappingOf(const mge_grid_mapping* mapping) {
        if (!mapping) return {};
        return {{mapping->origin_x, mapping->origin_z}, mapping->cell_size};
    }
    bool validTeam(int32_t team) {
        return team >= 0 && team < MGE_FOG_TEAMS;
    }
    mge::ScreenView viewOf(const mge_screen_view& view) {
        return {glm::make_mat4(view.view_projection), {view.width, view.height}};
    }
    mge::SelectMode modeOf(const mge_select_mode& mode) {
        const int value = mge::c_impl::enumValue(mode);
        return value == MGE_SELECT_ADD      ? mge::SelectMode::Add
               : value == MGE_SELECT_TOGGLE ? mge::SelectMode::Toggle
                                            : mge::SelectMode::Replace;
    }
    std::vector<mge::Entity> entitiesOf(const mge_entity* entities, std::size_t count) {
        std::vector<mge::Entity> all;
        for (std::size_t i = 0; entities && i < count; ++i) {
            all.push_back(mge::c_impl::toEngineEntity(entities[i]));
        }
        return all;
    }
    int32_t countOf(mge_selection& selection, mge::Registry& registry) {
        return static_cast<int32_t>(selection.selection.entities(registry).size());
    }
    // The registry, if the entity is one of it
    mge::Registry* registryWith(mge_app* app, mge_entity entity) {
        mge::Registry* const registry = mge::c_impl::appRegistry(app);
        return registry && registry->valid(mge::c_impl::toEngineEntity(entity)) ? registry : nullptr;
    }
    template <typename T> void put(mge::Registry& registry, mge::Entity entity, const T& value) {
        if (T* const there = registry.tryGet<T>(entity)) {
            *there = value;
        } else {
            registry.add<T>(entity, value);
        }
    }
} // namespace

extern "C" {

mge_fog* mge_fog_create(int32_t width, int32_t height) {
    if (width <= 0 || height <= 0) {
        mge::c_impl::setLastError("mge_fog_create: the size must be at least 1 x 1");
        return nullptr;
    }
    auto fog = std::make_unique<mge_fog>();
    fog->fog.reset({width, height});
    return fog.release();
}

void mge_fog_destroy(mge_fog* fog) {
    delete fog;
}

void mge_fog_set_height(mge_fog* fog, int32_t x, int32_t y, float height) {
    if (fog) fog->fog.setHeight({x, y}, heightOf(height));
}

void mge_fog_share_sight(mge_fog* fog, int32_t team, int32_t for_team, bool on) {
    if (fog) fog->fog.shareSight(team, for_team, on);
}

mge_fog_state mge_fog_get_state(const mge_fog* fog, int32_t x, int32_t y, int32_t team) {
    return fog ? static_cast<mge_fog_state>(fog->fog.state({x, y}, team)) : MGE_FOG_HIDDEN;
}

bool mge_fog_look(mge_fog* fog, uint32_t viewer, int32_t x, int32_t y, const mge_fog_viewer* how) {
    if (!fog || !how || !validTeam(how->team)) return false;
    fog->fog.look(viewer, {x, y}, viewerOf(*how));
    return true;
}

void mge_fog_forget(mge_fog* fog, uint32_t viewer) {
    if (fog) fog->fog.forget(viewer);
}

mge_result mge_fog_viewer_set(mge_app* app, mge_entity entity, const mge_fog_viewer* viewer) {
    mge::Registry* const registry = registryWith(app, entity);
    if (!registry || (viewer && !validTeam(viewer->team))) return MGE_ERROR_INVALID_ARGUMENT;
    if (viewer) {
        put(*registry, mge::c_impl::toEngineEntity(entity), viewerOf(*viewer));
    } else {
        registry->remove<mge::FogViewer>(mge::c_impl::toEngineEntity(entity));
    }
    return MGE_OK;
}

void mge_fog_update(mge_fog* fog, mge_app* app, const mge_grid_mapping* mapping) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (fog && registry && mappingOf(mapping).cellSize > 0.0f) {
        fog->fog.update(*registry, mappingOf(mapping));
    }
}

void mge_fog_explore(mge_fog* fog, int32_t x, int32_t y, int32_t team) {
    if (fog) fog->fog.explore({x, y}, team);
}

void mge_fog_explore_all(mge_fog* fog, int32_t team) {
    if (fog) fog->fog.exploreAll(team);
}

const char* mge_fog_save(mge_fog* fog) {
    if (!fog) return "";
    fog->saved = mge::json::write(fog->fog.save());
    return fog->saved.c_str();
}

bool mge_fog_load(mge_fog* fog, const char* json) {
    if (!fog || !json) return false;
    const mge::json::ParseResult parsed = mge::json::parse(json);
    return parsed && fog->fog.load(*parsed.value);
}

bool mge_fog_update_picture(mge_fog* fog, int32_t team, float dt) {
    return fog && validTeam(team) && fog->pictures[static_cast<std::size_t>(team)].update(fog->fog, team, dt);
}

const uint8_t* mge_fog_pixels(const mge_fog* fog, int32_t team) {
    if (!fog || !validTeam(team)) return nullptr;
    const std::vector<std::uint8_t>& pixels = fog->pictures[static_cast<std::size_t>(team)].pixels();
    return pixels.empty() ? nullptr : pixels.data();
}

mge_result mge_selectable_set(mge_app* app, mge_entity entity, const mge_selectable* selectable) {
    mge::Registry* const registry = registryWith(app, entity);
    if (!registry) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity it = mge::c_impl::toEngineEntity(entity);
    if (selectable) {
        const mge::Selectable* const before = registry->tryGet<mge::Selectable>(it);
        put(*registry, it,
            mge::Selectable{selectable->radius, selectable->team, selectable->kind, selectable->priority,
                            before && before->selected});
    } else {
        registry->remove<mge::Selectable>(it);
    }
    return MGE_OK;
}

bool mge_selectable_get(mge_app* app, mge_entity entity, mge_selectable* out_selectable) {
    mge::Registry* const registry = registryWith(app, entity);
    const mge::Selectable* const it =
        registry ? registry->tryGet<mge::Selectable>(mge::c_impl::toEngineEntity(entity)) : nullptr;
    if (!it || !out_selectable) return false;
    *out_selectable = {it->radius, it->team, it->kind, it->priority, it->selected};
    return true;
}

bool mge_screen_view_get(mge_app* app, mge_screen_view* out_view) {
    if (!app || !app->app || !out_view) return false;
    const glm::mat4 matrix = app->projMatrix * app->viewMatrix;
    std::copy_n(glm::value_ptr(matrix), 16, out_view->view_projection);
    const glm::uvec2 window = app->app->viewport();
    out_view->width = static_cast<float>(window.x);
    out_view->height = static_cast<float>(window.y);
    return true;
}

bool mge_screen_view_project(const mge_screen_view* view, const float position[3], float radius,
                             float out_point[2], float* out_radius) {
    if (!view || !position || !out_point) return false;
    const auto spot = viewOf(*view).project(glm::make_vec3(position), radius);
    if (!spot) return false;
    out_point[0] = spot->centre.x;
    out_point[1] = spot->centre.y;
    if (out_radius) *out_radius = spot->radius;
    return true;
}

bool mge_screen_view_ground(const mge_screen_view* view, const float point[2], float y,
                            float out_position[3]) {
    if (!view || !point || !out_position) return false;
    const auto there = viewOf(*view).ground({point[0], point[1]}, y);
    if (!there) return false;
    std::copy_n(glm::value_ptr(*there), 3, out_position);
    return true;
}

mge_entity mge_screen_view_entity_at(const mge_screen_view* view, mge_app* app, const float point[2],
                                     float slop) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!view || !registry || !point) return MGE_NULL_ENTITY;
    return mge::c_impl::fromEngineEntity(
        mge::entityAt(*registry, viewOf(*view), {point[0], point[1]}, {}, slop));
}

mge_selection* mge_selection_create(int32_t team) {
    auto selection = std::make_unique<mge_selection>();
    selection->selection.team = team;
    return selection.release();
}

void mge_selection_destroy(mge_selection* selection) {
    delete selection;
}

int32_t mge_selection_click(mge_selection* selection, mge_app* app, const mge_screen_view* view,
                            const float point[2], mge_select_mode mode) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!selection || !registry || !view || !point) return 0;
    selection->selection.click(*registry, viewOf(*view), {point[0], point[1]}, modeOf(mode));
    return countOf(*selection, *registry);
}

int32_t mge_selection_box(mge_selection* selection, mge_app* app, const mge_screen_view* view,
                          const float from[2], const float to[2], mge_select_mode mode) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!selection || !registry || !view || !from || !to) return 0;
    selection->selection.box(*registry, viewOf(*view), {from[0], from[1]}, {to[0], to[1]}, modeOf(mode));
    return countOf(*selection, *registry);
}

int32_t mge_selection_kind_at(mge_selection* selection, mge_app* app, const mge_screen_view* view,
                              const float point[2], mge_select_mode mode) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!selection || !registry || !view || !point) return 0;
    selection->selection.kindAt(*registry, viewOf(*view), {point[0], point[1]}, modeOf(mode));
    return countOf(*selection, *registry);
}

int32_t mge_selection_set(mge_selection* selection, mge_app* app, const mge_entity* entities, size_t count,
                          mge_select_mode mode) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!selection || !registry) return 0;
    selection->selection.select(*registry, entitiesOf(entities, count), modeOf(mode));
    return countOf(*selection, *registry);
}

int32_t mge_selection_entities(mge_selection* selection, mge_app* app, mge_entity* out_entities,
                               size_t capacity) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!selection || !registry) return 0;
    const std::vector<mge::Entity>& all = selection->selection.entities(*registry);
    for (std::size_t i = 0; out_entities && i < std::min(capacity, all.size()); ++i) {
        out_entities[i] = mge::c_impl::fromEngineEntity(all[i]);
    }
    return static_cast<int32_t>(all.size());
}

void mge_selection_store(mge_selection* selection, mge_app* app, int32_t group) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (selection && registry) selection->selection.store(*registry, group);
}

int32_t mge_selection_recall(mge_selection* selection, mge_app* app, int32_t group, mge_select_mode mode) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!selection || !registry || !selection->selection.recall(*registry, group, modeOf(mode))) return 0;
    return countOf(*selection, *registry);
}

void mge_nav_agent_default(mge_nav_agent* agent) {
    if (!agent) return;
    const mge::NavAgent plain;
    *agent = {plain.maxSpeed, plain.maxAccel, plain.radius, plain.separationStrength, {0.0f, 0.0f}};
}

mge_result mge_nav_agent_set(mge_app* app, mge_entity entity, const mge_nav_agent* agent) {
    mge::Registry* const registry = registryWith(app, entity);
    if (!registry) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity it = mge::c_impl::toEngineEntity(entity);
    if (!agent) {
        registry->remove<mge::NavAgent>(it);
        return MGE_OK;
    }
    const mge::NavAgent* const before = registry->tryGet<mge::NavAgent>(it);
    mge::NavAgent next = before ? *before : mge::NavAgent{};
    next.maxSpeed = agent->max_speed;
    next.maxAccel = agent->max_accel;
    next.radius = agent->radius;
    next.separationStrength = agent->separation;
    put(*registry, it, next);
    return MGE_OK;
}

bool mge_nav_agent_get(mge_app* app, mge_entity entity, mge_nav_agent* out_agent) {
    mge::Registry* const registry = registryWith(app, entity);
    const mge::NavAgent* const it =
        registry ? registry->tryGet<mge::NavAgent>(mge::c_impl::toEngineEntity(entity)) : nullptr;
    if (!it || !out_agent) return false;
    *out_agent = {
        it->maxSpeed, it->maxAccel, it->radius, it->separationStrength, {it->velocity.x, it->velocity.y}};
    return true;
}

mge_result mge_formation_offsets(mge_formation formation, size_t count, float spacing, float* out_offsets) {
    const int shape = mge::c_impl::enumValue(formation);
    if (shape < MGE_FORMATION_BOX || shape > MGE_FORMATION_CIRCLE || (count > 0 && !out_offsets)) {
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    for (const glm::vec2 place : mge::formationOffsets(static_cast<mge::Formation>(shape), count, spacing)) {
        *out_offsets++ = place.x;
        *out_offsets++ = place.y;
    }
    return MGE_OK;
}

void mge_move_options_default(mge_move_options* options) {
    if (!options) return;
    *options = {sizeof(mge_move_options), MGE_FORMATION_BOX, 0.0f, {0.0f, 0.0f}, false, true};
}

mge_group_orders* mge_group_orders_create(int32_t width, int32_t height, const float* costs,
                                          const mge_grid_mapping* mapping) {
    const mge::NavGridMapping grid = mappingOf(mapping);
    if (width <= 0 || height <= 0 || !costs || !(grid.cellSize > 0.0f)) {
        mge::c_impl::setLastError("mge_group_orders_create: needs a size, costs and cells larger than 0");
        return nullptr;
    }
    auto orders = std::make_unique<mge_group_orders>();
    const std::size_t cells = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    orders->orders.setMap({width, height}, std::vector<float>(costs, costs + cells), grid);
    return orders.release();
}

void mge_group_orders_destroy(mge_group_orders* orders) {
    delete orders;
}

void mge_group_orders_set_cost(mge_group_orders* orders, int32_t x, int32_t y, float cost) {
    if (orders) orders->orders.setCost({x, y}, cost);
}

int32_t mge_group_orders_move(mge_group_orders* orders, mge_app* app, const mge_entity* units, size_t count,
                              const float target[3], const mge_move_options* options) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!orders || !registry || !target || (count > 0 && !units)) {
        mge::c_impl::setLastError("mge_group_orders_move: orders, app, units and target are needed");
        return -1;
    }
    mge_move_options local;
    mge_move_options_default(&local);
    if (options && !mge::c_impl::readStruct(*options, local, "mge_move_options")) return -1;
    const int shape = mge::c_impl::enumValue(local.formation);
    if (shape < MGE_FORMATION_BOX || shape > MGE_FORMATION_CIRCLE) {
        mge::c_impl::setLastError("mge_group_orders_move: there is no such formation");
        return -1;
    }
    mge::GroupOrders::Options how;
    how.formation = static_cast<mge::Formation>(shape);
    how.spacing = local.spacing;
    if (local.facing[0] != 0.0f || local.facing[1] != 0.0f) {
        how.facing = glm::vec2(local.facing[0], local.facing[1]);
    }
    how.queue = local.queue;
    how.keepTogether = local.keep_together;
    return static_cast<int32_t>(
        orders->orders.move(*registry, entitiesOf(units, count), glm::make_vec3(target), how));
}

void mge_group_orders_stop(mge_group_orders* orders, mge_app* app, const mge_entity* units, size_t count) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (orders && registry) orders->orders.stop(*registry, entitiesOf(units, count));
}

void mge_group_orders_step(mge_group_orders* orders, mge_app* app, float dt) {
    mge::Registry* const registry = mge::c_impl::appRegistry(app);
    if (!orders || !registry) return;
    constexpr std::size_t kWorthSharing = 128;
    const bool shared = app->app && registry->count<mge::UnitOrders>() >= kWorthSharing;
    orders->orders.step(*registry, dt, shared ? &app->app->jobs() : nullptr);
}

int32_t mge_unit_moves(mge_app* app, mge_entity entity, float out_place[2]) {
    mge::Registry* const registry = registryWith(app, entity);
    const mge::UnitOrders* const it =
        registry ? registry->tryGet<mge::UnitOrders>(mge::c_impl::toEngineEntity(entity)) : nullptr;
    if (!it || !it->moving()) return 0;
    if (out_place) {
        out_place[0] = it->moves.front().place.x;
        out_place[1] = it->moves.front().place.y;
    }
    return static_cast<int32_t>(it->moves.size());
}

bool mge_unit_set_hold(mge_app* app, mge_entity entity, bool hold) {
    mge::Registry* const registry = registryWith(app, entity);
    mge::UnitOrders* const it =
        registry ? registry->tryGet<mge::UnitOrders>(mge::c_impl::toEngineEntity(entity)) : nullptr;
    if (it) it->hold = hold;
    return it != nullptr;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
