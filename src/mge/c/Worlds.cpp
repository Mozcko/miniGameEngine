// NOLINTBEGIN(readability-identifier-naming)
// C API: large worlds (#382) – floating origin and cell streaming.
#include <mge/c/mge_c_internal.h>

#include <mge/core/Json.h>
#include <mge/core/world/FloatingOrigin.h>
#include <mge/core/world/WorldPartition.h>

#include <algorithm>
#include <cstring>

struct mge_floating_origin {
    mge::FloatingOrigin origin;
    mge_floating_origin(double threshold, double granularity) : origin(threshold, granularity) {}
};

struct mge_cell_streamer {
    mge_app* app = nullptr;
    std::unique_ptr<mge::CellStreamer> streamer;
};

namespace {

    glm::vec3 vec3Of(const float* v) {
        return v ? glm::vec3(v[0], v[1], v[2]) : glm::vec3(0.0f);
    }

} // namespace

extern "C" {

/* --- Floating origin --- */

mge_floating_origin* mge_floating_origin_create(double threshold, double granularity) {
    if (threshold <= 0.0 || granularity <= 0.0) {
        mge::c_impl::setLastError("mge_floating_origin_create: threshold and granularity must be > 0");
        return nullptr;
    }
    return new mge_floating_origin(threshold, granularity);
}

void mge_floating_origin_destroy(mge_floating_origin* origin) {
    delete origin;
}

bool mge_floating_origin_update(mge_floating_origin* origin, mge_app* app, const float focus[3],
                                float out_shift[3]) {
    if (!origin || !focus) return false;
    const std::optional<glm::vec3> shift = app && app->world
                                               ? origin->origin.update(app->world->registry(), vec3Of(focus))
                                               : origin->origin.update(vec3Of(focus));
    if (!shift) return false;
    if (out_shift) {
        out_shift[0] = shift->x;
        out_shift[1] = shift->y;
        out_shift[2] = shift->z;
    }
    return true;
}

void mge_floating_origin_get(const mge_floating_origin* origin, double out_origin[3]) {
    if (!origin || !out_origin) return;
    const glm::dvec3& o = origin->origin.origin();
    out_origin[0] = o.x;
    out_origin[1] = o.y;
    out_origin[2] = o.z;
}

void mge_floating_origin_to_world(const mge_floating_origin* origin, const float local[3],
                                  double out_world[3]) {
    if (!origin || !local || !out_world) return;
    const glm::dvec3 w = origin->origin.toWorld(vec3Of(local));
    out_world[0] = w.x;
    out_world[1] = w.y;
    out_world[2] = w.z;
}

void mge_floating_origin_to_local(const mge_floating_origin* origin, const double world[3],
                                  float out_local[3]) {
    if (!origin || !world || !out_local) return;
    const glm::vec3 l = origin->origin.toLocal(glm::dvec3(world[0], world[1], world[2]));
    out_local[0] = l.x;
    out_local[1] = l.y;
    out_local[2] = l.z;
}

int32_t mge_floating_origin_rebase_count(const mge_floating_origin* origin) {
    return origin ? origin->origin.rebaseCount() : 0;
}

/* --- Cell streaming --- */

void mge_partition_settings_default(mge_partition_settings* settings) {
    if (!settings) return;
    const mge::PartitionSettings d;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->cell_size = d.cellSize;
    settings->load_radius = d.loadRadius;
    settings->unload_radius = d.unloadRadius;
    settings->vertical = d.vertical;
    settings->max_loads_per_update = d.maxLoadsPerUpdate;
}

mge_cell_streamer* mge_cell_streamer_create(mge_app* app, mge_floating_origin* origin,
                                            const mge_partition_settings* settings, mge_cell_loader_fn loader,
                                            void* user_data) {
    if (!app || !app->world || !origin || !loader) {
        mge::c_impl::setLastError("mge_cell_streamer_create: app, origin and loader are required");
        return nullptr;
    }
    mge_partition_settings s;
    mge_partition_settings_default(&s);
    if (settings) {
        if (settings->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError("mge_cell_streamer_create: set settings.struct_size");
            return nullptr;
        }
        std::memcpy(&s, settings, std::min(settings->struct_size, sizeof(s)));
    }
    mge::PartitionSettings ps;
    ps.cellSize = s.cell_size > 0.0 ? s.cell_size : ps.cellSize;
    ps.loadRadius = s.load_radius > 0.0 ? s.load_radius : ps.loadRadius;
    ps.unloadRadius = std::max(s.unload_radius, ps.loadRadius);
    ps.vertical = s.vertical;
    ps.maxLoadsPerUpdate = s.max_loads_per_update > 0 ? s.max_loads_per_update : ps.maxLoadsPerUpdate;

    // The C loader runs on the main thread (no JobSystem), so it may touch the game's own state
    mge::CellStreamer::Loader load =
        [loader, user_data](const mge::CellCoord& cell) -> std::optional<mge::json::Value> {
        const char* text = loader(cell.x, cell.y, cell.z, user_data);
        if (!text) return std::nullopt;
        mge::json::ParseResult parsed = mge::json::parse(text);
        if (!parsed) {
            MGE_LOG_WARN("C API", "Cell (", cell.x, ", ", cell.y, ", ", cell.z, "): invalid JSON (",
                         parsed.error, ")");
            return std::nullopt;
        }
        return std::move(parsed.value);
    };

    auto* streamer = new mge_cell_streamer();
    streamer->app = app;
    streamer->streamer = std::make_unique<mge::CellStreamer>(
        app->world->registry(), mge::c_impl::appReflection(*app), origin->origin, ps, std::move(load));
    mge::c_impl::addShutdownHook(*app, streamer, [streamer]() {
        streamer->streamer.reset();
        streamer->app = nullptr;
    });
    return streamer;
}

void mge_cell_streamer_destroy(mge_cell_streamer* streamer) {
    if (!streamer) return;
    mge::c_impl::removeShutdownHook(streamer->app, streamer);
    delete streamer;
}

void mge_cell_streamer_update(mge_cell_streamer* streamer, const float focus[3]) {
    if (streamer && streamer->streamer && focus) streamer->streamer->update(vec3Of(focus));
}

void mge_cell_streamer_flush(mge_cell_streamer* streamer, const float focus[3]) {
    if (streamer && streamer->streamer && focus) streamer->streamer->flush(vec3Of(focus));
}

uint32_t mge_cell_streamer_resident_count(const mge_cell_streamer* streamer) {
    return streamer && streamer->streamer ? static_cast<uint32_t>(streamer->streamer->stats().loaded) : 0;
}

uint32_t mge_cell_streamer_entity_count(const mge_cell_streamer* streamer) {
    return streamer && streamer->streamer ? static_cast<uint32_t>(streamer->streamer->stats().entities) : 0;
}

int32_t mge_cell_streamer_cell_entities(const mge_cell_streamer* streamer, int32_t x, int32_t y, int32_t z) {
    if (!streamer || !streamer->streamer) return -1;
    const std::vector<mge::Entity>* entities = streamer->streamer->cellEntities(mge::CellCoord{x, y, z});
    return entities ? static_cast<int32_t>(entities->size()) : -1;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
