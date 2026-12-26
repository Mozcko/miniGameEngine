// NOLINTBEGIN(readability-identifier-naming)
// C API: terrain from a grid of heights (#525)
#include <mge/c/mge_c_internal.h>

#include <mge/core/Assets.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/procgen/Image.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

    glm::vec3 toVec3(const float v[3]) {
        return v ? glm::vec3(v[0], v[1], v[2]) : glm::vec3(0.0f);
    }
    void store(const glm::vec3& v, float out[3]) {
        if (!out) return;
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }

    // What the caller's struct has, over the defaults that `out` comes with
    template <typename T> bool readStruct(const T* in, T& out, const char* name) {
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

    mge::JobSystem* jobsOf(const mge_terrain& terrain) {
        return terrain.app && terrain.app->app ? &terrain.app->app->jobs() : nullptr;
    }

    mge_terrain* wrap(mge_app* app, mge::Heightfield field) {
        auto* terrain = new mge_terrain();
        terrain->field = std::make_shared<mge::Heightfield>(std::move(field));
        terrain->collider =
            std::make_shared<mge::MeshCollider>(mge::MeshCollider::fromHeightfield(terrain->field));
        terrain->app = app;
        if (app) {
            mge::c_impl::addShutdownHook(*app, terrain, [terrain]() {
                terrain->drawn.reset();
                terrain->app = nullptr;
            });
        }
        return terrain;
    }

    mge::SplatMap& splatOf(mge_terrain& terrain) {
        if (!terrain.splat) {
            terrain.splat = std::make_shared<mge::SplatMap>(mge::SplatMap::over(*terrain.field));
            if (terrain.drawn) terrain.drawn->setSplatMap(terrain.splat);
        }
        return *terrain.splat;
    }

    // nullptr in headless apps
    mge::Terrain* drawnOf(mge_terrain& terrain) {
        if (!terrain.drawn && terrain.app && terrain.app->gpu) {
            terrain.drawn = std::make_shared<mge::Terrain>(terrain.app->gpu->device(), terrain.settings);
            terrain.drawn->setHeightfield(terrain.field);
            terrain.drawn->setSplatMap(terrain.splat);
        }
        return terrain.drawn.get();
    }

} // namespace

extern "C" {

mge_terrain* mge_terrain_create(mge_app* app, int32_t samples_x, int32_t samples_z, float spacing,
                                const float origin[3]) {
    constexpr int32_t kMaxSamples = 16385;
    if (samples_x < 2 || samples_z < 2 || samples_x > kMaxSamples || samples_z > kMaxSamples ||
        !(spacing > 0.0f)) {
        mge::c_impl::setLastError(
            "mge_terrain_create: 2 to 16385 samples in each direction and a spacing over 0");
        return nullptr;
    }
    return wrap(app, mge::Heightfield(glm::ivec2(samples_x, samples_z), spacing, toVec3(origin)));
}

mge_terrain* mge_terrain_create_from_png(mge_app* app, const char* path, float min_height, float max_height,
                                         float spacing, const float origin[3]) {
    if (!path || !(spacing > 0.0f)) {
        mge::c_impl::setLastError("mge_terrain_create_from_png: a path and a spacing over 0 are needed");
        return nullptr;
    }
    const auto bytes = mge::readAssetFile(path);
    std::string error = "can't read the file";
    const auto image = bytes ? mge::decodePng(bytes->data(), bytes->size(), &error) : std::nullopt;
    if (!image || image->width() < 2 || image->height() < 2) {
        mge::c_impl::setLastError(std::string(path) + ": " + (image ? "smaller than 2 x 2" : error));
        return nullptr;
    }
    return wrap(app, mge::Heightfield::fromImage(*image, min_height, max_height, spacing, toVec3(origin)));
}

void mge_terrain_destroy(mge_terrain* terrain) {
    if (!terrain) return;
    mge::c_impl::removeShutdownHook(terrain->app, terrain);
    delete terrain;
}

void mge_terrain_get_size(const mge_terrain* terrain, int32_t* out_samples_x, int32_t* out_samples_z) {
    const glm::ivec2 size = terrain ? terrain->field->size() : glm::ivec2(0);
    if (out_samples_x) *out_samples_x = size.x;
    if (out_samples_z) *out_samples_z = size.y;
}

void mge_terrain_set_origin(mge_terrain* terrain, const float origin[3]) {
    if (!terrain || !origin) return;
    terrain->field->setOrigin(toVec3(origin));
    if (terrain->splat) terrain->splat->setOrigin({origin[0], origin[2]});
}

/* --- Heights --- */

mge_result mge_terrain_set_heights(mge_terrain* terrain, const float* heights, size_t count) {
    if (!terrain || !heights) return MGE_ERROR_INVALID_ARGUMENT;
    if (count == terrain->field->heights().size() && terrain->field->assign({heights, heights + count}))
        return MGE_OK;
    mge::c_impl::setLastError("mge_terrain_set_heights: the terrain has " +
                              std::to_string(terrain->field->heights().size()) + " samples");
    return MGE_ERROR_INVALID_ARGUMENT;
}

mge_result mge_terrain_get_heights(const mge_terrain* terrain, float* out_heights, size_t count) {
    if (!terrain || !out_heights) return MGE_ERROR_INVALID_ARGUMENT;
    const std::vector<float>& heights = terrain->field->heights();
    if (count != heights.size()) {
        mge::c_impl::setLastError("mge_terrain_get_heights: the terrain has " +
                                  std::to_string(heights.size()) + " samples");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    std::copy(heights.begin(), heights.end(), out_heights);
    return MGE_OK;
}

void mge_terrain_noise_default(mge_terrain_noise* noise) {
    if (!noise) return;
    const mge::HeightNoise d;
    std::memset(noise, 0, sizeof(*noise));
    noise->struct_size = sizeof(*noise);
    noise->seed = d.seed;
    noise->height = d.height;
    noise->size = d.size;
    noise->octaves = d.octaves;
    noise->bend = d.bend;
    noise->ridged = d.ridged;
    noise->sharpness = d.sharpness;
}

mge_result mge_terrain_add_noise(mge_terrain* terrain, const mge_terrain_noise* noise) {
    if (!terrain) return MGE_ERROR_INVALID_ARGUMENT;
    mge_terrain_noise n;
    mge_terrain_noise_default(&n);
    if (!readStruct(noise, n, "mge_terrain_noise")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!(n.size > 0.0f) || n.octaves < 1 || n.octaves > 16) {
        mge::c_impl::setLastError("mge_terrain_add_noise: a size over 0 and 1 to 16 octaves");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    terrain->field->addNoise({n.seed, n.height, n.size, n.octaves, n.bend, n.ridged, n.sharpness},
                             jobsOf(*terrain));
    return MGE_OK;
}

void mge_terrain_raise(mge_terrain* terrain, float x, float z, float radius, float amount) {
    if (terrain) terrain->field->raise({x, z}, radius, amount);
}

void mge_terrain_flatten(mge_terrain* terrain, float x, float z, float radius, float height, float strength) {
    if (terrain) terrain->field->flatten({x, z}, radius, height, strength);
}

void mge_terrain_smooth(mge_terrain* terrain, float x, float z, float radius, float strength) {
    if (!terrain) return;
    if (radius > 0.0f)
        terrain->field->smooth({x, z}, radius, strength);
    else
        terrain->field->smooth(int(std::lround(std::clamp(strength, 0.0f, 1000.0f))));
}

float mge_terrain_height_at(const mge_terrain* terrain, float x, float z) {
    return terrain ? terrain->field->height(x, z) : 0.0f;
}

void mge_terrain_normal_at(const mge_terrain* terrain, float x, float z, float out_normal[3]) {
    store(terrain ? terrain->field->normal(x, z) : glm::vec3(0.0f, 1.0f, 0.0f), out_normal);
}

bool mge_terrain_raycast(const mge_terrain* terrain, const float origin[3], const float direction[3],
                         float max_distance, float out_point[3], float out_normal[3]) {
    if (!terrain || !origin || !direction) return false;
    const glm::vec3 along = toVec3(direction);
    const float length = glm::length(along);
    if (!(length > 0.0f)) return false;
    const auto hit = terrain->field->raycast(mge::Ray{toVec3(origin), along / length}, max_distance);
    if (!hit) return false;
    store(hit->point, out_point);
    store(hit->normal, out_normal);
    return true;
}

/* --- Layers --- */

void mge_terrain_paint(mge_terrain* terrain, float x, float z, float radius, int32_t layer, float strength) {
    if (terrain && layer >= 0 && layer < MGE_TERRAIN_LAYERS)
        splatOf(*terrain).paint({x, z}, radius, layer, strength);
}

void mge_terrain_rule_default(mge_terrain_rule* rule) {
    if (!rule) return;
    const mge::SplatRule d;
    std::memset(rule, 0, sizeof(*rule));
    rule->struct_size = sizeof(*rule);
    rule->min_height = d.minHeight;
    rule->max_height = d.maxHeight;
    rule->height_blend = d.heightBlend;
    rule->min_slope = d.minSlope;
    rule->max_slope = d.maxSlope;
    rule->slope_blend = d.slopeBlend;
    rule->strength = d.strength;
    rule->noise = d.noise;
    rule->noise_size = d.noiseSize;
}

mge_result mge_terrain_apply_rules(mge_terrain* terrain, const mge_terrain_rule* rules, int32_t count) {
    if (!terrain || !rules || count < 0) return MGE_ERROR_INVALID_ARGUMENT;
    if (count > 0 && rules[0].struct_size < sizeof(size_t)) {
        mge::c_impl::setLastError("Invalid mge_terrain_rule.struct_size: set it to sizeof(mge_terrain_rule)");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    std::vector<mge::SplatRule> list;
    // The caller's structs may be smaller than ours: its size is the step from one to the next
    const char* next = reinterpret_cast<const char*>(rules);
    for (int32_t i = 0; i < count; ++i, next += rules[0].struct_size) {
        mge_terrain_rule r;
        mge_terrain_rule_default(&r);
        std::memcpy(&r, next, std::min(rules[0].struct_size, sizeof(r)));
        if (r.layer < 0 || r.layer >= MGE_TERRAIN_LAYERS || r.struct_size != rules[0].struct_size) {
            mge::c_impl::setLastError("mge_terrain_apply_rules: rule " + std::to_string(i) +
                                      " has a layer that isn't 0 to 7, or another struct_size");
            return MGE_ERROR_INVALID_ARGUMENT;
        }
        list.push_back({r.layer, r.min_height, r.max_height, r.height_blend, r.min_slope, r.max_slope,
                        r.slope_blend, r.strength, r.noise, r.noise_size, r.seed});
    }
    splatOf(*terrain).apply(*terrain->field, list, jobsOf(*terrain));
    return MGE_OK;
}

int32_t mge_terrain_layer_at(const mge_terrain* terrain, float x, float z) {
    return terrain && terrain->splat ? terrain->splat->strongest(x, z) : 0;
}

void mge_terrain_settings_default(mge_terrain_settings* settings) {
    if (!settings) return;
    const mge::TerrainSettings d;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->detail = d.detail;
    settings->texture_size = d.textureSize;
    settings->pbr = d.shading == mge::Shading::Pbr;
    settings->receives_decals = d.receivesDecals;
    settings->variation = d.variation;
    settings->variation_size = d.variationSize;
}

mge_result mge_terrain_set_settings(mge_terrain* terrain, const mge_terrain_settings* settings) {
    if (!terrain) return MGE_ERROR_INVALID_ARGUMENT;
    mge_terrain_settings s;
    mge_terrain_settings_default(&s);
    if (!readStruct(settings, s, "mge_terrain_settings")) return MGE_ERROR_INVALID_ARGUMENT;
    if (s.texture_size < 1 || s.texture_size > 4096) {
        mge::c_impl::setLastError("Invalid mge_terrain_settings.texture_size: 1 to 4096");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    terrain->settings.detail = s.detail;
    if (!terrain->drawn) terrain->settings.textureSize = s.texture_size;
    terrain->settings.shading = s.pbr ? mge::Shading::Pbr : mge::Shading::Lambert;
    terrain->settings.receivesDecals = s.receives_decals;
    terrain->settings.variation = std::clamp(s.variation, 0.0f, 1.0f);
    terrain->settings.variationSize = std::max(s.variation_size, 0.01f);
    if (terrain->drawn) terrain->drawn->setSettings(terrain->settings);
    return MGE_OK;
}

void mge_terrain_layer_default(mge_terrain_layer* layer) {
    if (!layer) return;
    const mge::TerrainLayer d;
    std::memset(layer, 0, sizeof(*layer));
    layer->struct_size = sizeof(*layer);
    store(d.color, layer->color);
    layer->tile_size = d.tileSize;
    layer->roughness = d.roughness;
    layer->metallic = d.metallic;
    layer->normal_scale = d.normalScale;
}

mge_result mge_terrain_set_layer(mge_terrain* terrain, int32_t index, const mge_terrain_layer* layer) {
    if (!terrain || index < 0 || index >= MGE_TERRAIN_LAYERS) return MGE_ERROR_INVALID_ARGUMENT;
    mge_terrain_layer in;
    mge_terrain_layer_default(&in);
    if (!readStruct(layer, in, "mge_terrain_layer")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!terrain->app || !terrain->app->gpu) return MGE_OK; // Headless: nothing to draw
    mge::TerrainLayer l;
    const auto use = [](const mge_texture* texture, const mge::Texture2D*& out) {
        if (texture && !texture->alive) return false;
        if (texture) out = &texture->gpu();
        return true;
    };
    if (!use(in.albedo, l.albedo) || !use(in.normal, l.normal) ||
        !use(in.metallic_roughness, l.metallicRoughness)) {
        mge::c_impl::setLastError("Terrain layer " + std::to_string(index) +
                                  ": a texture isn't loaded, or was destroyed");
        return MGE_ERROR_INVALID_HANDLE;
    }
    l.color = toVec3(in.color);
    l.tileSize = std::max(in.tile_size, 0.001f);
    l.roughness = in.roughness;
    l.metallic = in.metallic;
    l.normalScale = in.normal_scale;
    l.triplanar = in.triplanar;
    if (drawnOf(*terrain)->setLayer(index, l)) return MGE_OK;
    mge::c_impl::setLastError("Terrain layer " + std::to_string(index) + ": the GPU can't create it");
    return MGE_ERROR_GPU;
}

void mge_renderer_draw_terrain(mge_app* app, mge_terrain* terrain) {
    if (!app || !terrain || terrain->app != app || !drawnOf(*terrain)) return;
    app->terrains.push_back({terrain->drawn, app->drawLayers});
}

/* --- Standing on it --- */

mge_result mge_rigid_body_set_terrain(mge_app* app, mge_entity entity, const mge_terrain* terrain) {
    if (!app || !app->world || !terrain) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    if (!app->world->registry().valid(e)) return MGE_ERROR_INVALID_HANDLE;
    app->world->registry().add<mge::RigidBody>(e, mge::RigidBody::staticMesh(terrain->collider));
    return MGE_OK;
}

mge_result mge_terrain_move_capsule(const mge_terrain* terrain, const float feet[3], float radius,
                                    float height, const float delta[3], float max_slope, bool was_grounded,
                                    mge_terrain_move* out_move) {
    if (!terrain || !feet || !delta || !out_move || !(radius > 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    mge::CapsuleMoveOptions options;
    options.maxSlopeAngle = max_slope;
    options.wasGrounded = was_grounded;
    options.allowGroundSnap = delta[1] <= 0.0f; // Not in a jump
    const mge::CapsuleMoveResult r =
        mge::moveCapsule(mge::Capsule{toVec3(feet), radius, std::max(height, 2.0f * radius)}, toVec3(delta),
                         *terrain->collider, options);
    store(r.feet, out_move->feet);
    store(r.groundNormal, out_move->ground_normal);
    out_move->grounded = r.grounded;
    out_move->on_steep_slope = r.onSteepSlope;
    out_move->hit_wall = r.hitWall;
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
