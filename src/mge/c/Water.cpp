// NOLINTBEGIN(readability-identifier-naming)
// C API: water, reflection probes and reflections of what is in view (#526)
#include <mge/c/mge_c_internal.h>

#include <mge/core/ReflectionProbe.h>
#include <mge/core/Water.h>

#include <algorithm>
#include <cstring>
#include <string>

using mge::c_impl::toEngineEntity;

namespace {

    glm::vec3 toVec3(const float v[3]) {
        return glm::vec3(v[0], v[1], v[2]);
    }
    void store(const glm::vec3& v, float out[3]) {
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

    bool readWater(const mge_water* in, mge::WaterMaterial& out) {
        mge_water w;
        mge_water_default(&w);
        if (!readStruct(in, w, "mge_water")) return false;
        out.waves.height = w.wave_height;
        out.waves.length = w.wave_length;
        out.waves.speed = w.wave_speed;
        out.waves.direction = {w.wave_direction[0], w.wave_direction[1]};
        out.waves.spread = w.wave_spread;
        out.color = toVec3(w.color);
        out.absorption = toVec3(w.absorption);
        out.refraction = w.refraction;
        out.ripples = w.ripples;
        out.rippleSize = w.ripple_size;
        out.roughness = w.roughness;
        out.reflection = w.reflection;
        out.screenReflections = w.screen_reflections;
        out.foamColor = toVec3(w.foam_color);
        out.foam = w.foam;
        return true;
    }

} // namespace

namespace mge::c_impl {

    void updateReflections(mge_app& app, const SceneFrame& scene,
                           const std::function<void(MeshRenderer&, const SceneView&)>& draw,
                           const std::function<void(ShadowPass&, const SceneView&)>& castShadows) {
        app.meshRenderer->setScreenReflections(app.screenReflections);
        bool any = false;
        app.world->registry().each<ReflectionProbe>([&](Entity, const ReflectionProbe&) { any = true; });
        if (any && !app.probes) app.probes = std::make_unique<ReflectionProbes>(app.gpu->device());
        if (any) {
            app.probes->shadows = app.shadowSettings;
            app.probes->update(*app.meshRenderer, scene, app.world->registry(), draw, castShadows);
        }
        app.meshRenderer->setReflectionProbes(any ? app.probes.get() : nullptr);
    }

} // namespace mge::c_impl

extern "C" {

/* --- Water --- */

void mge_water_default(mge_water* water) {
    if (!water) return;
    const mge::WaterMaterial d;
    std::memset(water, 0, sizeof(*water));
    water->struct_size = sizeof(*water);
    water->wave_height = d.waves.height;
    water->wave_length = d.waves.length;
    water->wave_speed = d.waves.speed;
    water->wave_direction[0] = d.waves.direction.x;
    water->wave_direction[1] = d.waves.direction.y;
    water->wave_spread = d.waves.spread;
    store(d.color, water->color);
    store(d.absorption, water->absorption);
    water->refraction = d.refraction;
    water->ripples = d.ripples;
    water->ripple_size = d.rippleSize;
    water->roughness = d.roughness;
    water->reflection = d.reflection;
    water->screen_reflections = d.screenReflections;
    store(d.foamColor, water->foam_color);
    water->foam = d.foam;
}

mge_result mge_renderer_draw_water(mge_app* app, mge_mesh* mesh, const float model[16],
                                   const mge_water* water, double time) {
    mge::WaterMaterial material;
    if (!app || !readWater(water, material)) return MGE_ERROR_INVALID_ARGUMENT;
    if (!app->gpu) return MGE_OK; // Headless: nothing to draw
    if (!mesh || !mesh->alive) return MGE_ERROR_INVALID_HANDLE;
    if (app->gpu->frame() && app->meshRenderer)
        app->waters.push_back(
            {mesh, model ? glm::make_mat4(model) : glm::mat4(1.0f), material, time, app->drawLayers});
    return MGE_OK;
}

float mge_water_height_at(const mge_water* water, float x, float z, double time) {
    mge::WaterMaterial material;
    return readWater(water, material) ? mge::waterHeight(material.waves, {x, z}, time) : 0.0f;
}

void mge_water_normal_at(const mge_water* water, float x, float z, double time, float out_normal[3]) {
    if (!out_normal) return;
    mge::WaterMaterial material;
    const bool valid = readWater(water, material);
    store(valid ? mge::waterNormal(material.waves, {x, z}, time) : glm::vec3(0.0f, 1.0f, 0.0f), out_normal);
}

/* --- Reflection probes --- */

void mge_reflection_probe_default(mge_reflection_probe* probe) {
    if (!probe) return;
    const mge::ReflectionProbe d;
    store(d.size, probe->size);
    store(d.offset, probe->offset);
    probe->blend = d.blend;
    probe->intensity = d.intensity;
    probe->diffuse = d.diffuse;
    probe->box_projection = d.boxProjection;
    probe->enabled = d.enabled;
    probe->layers = d.layers;
    probe->revision = d.revision;
}

mge_result mge_reflection_probe_set(mge_app* app, mge_entity entity, const mge_reflection_probe* probe) {
    if (!app || !app->world || !probe) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity e = toEngineEntity(entity);
    if (!app->world->registry().valid(e)) return MGE_ERROR_INVALID_HANDLE;
    mge::ReflectionProbe p;
    p.size = toVec3(probe->size);
    p.offset = toVec3(probe->offset);
    p.blend = probe->blend;
    p.intensity = probe->intensity;
    p.diffuse = probe->diffuse;
    p.boxProjection = probe->box_projection;
    p.enabled = probe->enabled;
    p.layers = probe->layers;
    p.revision = probe->revision;
    app->world->registry().add<mge::ReflectionProbe>(e, p);
    return MGE_OK;
}

mge_result mge_reflection_probe_get(mge_app* app, mge_entity entity, mge_reflection_probe* out_probe) {
    if (!app || !app->world || !out_probe) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::ReflectionProbe* p =
        app->world->registry().tryGet<mge::ReflectionProbe>(toEngineEntity(entity));
    if (!p) return MGE_ERROR_NOT_FOUND;
    store(p->size, out_probe->size);
    store(p->offset, out_probe->offset);
    out_probe->blend = p->blend;
    out_probe->intensity = p->intensity;
    out_probe->diffuse = p->diffuse;
    out_probe->box_projection = p->boxProjection;
    out_probe->enabled = p->enabled;
    out_probe->layers = p->layers;
    out_probe->revision = p->revision;
    return MGE_OK;
}

bool mge_reflection_probe_has(mge_app* app, mge_entity entity) {
    return app && app->world && app->world->registry().has<mge::ReflectionProbe>(toEngineEntity(entity));
}

void mge_reflection_probe_remove(mge_app* app, mge_entity entity) {
    if (app && app->world) app->world->registry().remove<mge::ReflectionProbe>(toEngineEntity(entity));
}

void mge_renderer_refresh_probes(mge_app* app) {
    if (app && app->probes) app->probes->invalidate();
}

/* --- Reflections of what is in view --- */

void mge_screen_reflections_default(mge_screen_reflections* settings) {
    if (!settings) return;
    const mge::ScreenReflectionSettings d;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->enabled = true;
    settings->max_distance = d.maxDistance;
    settings->max_roughness = d.maxRoughness;
    settings->thickness = d.thickness;
    settings->intensity = d.intensity;
    settings->steps = d.steps;
}

mge_result mge_renderer_set_screen_reflections(mge_app* app, const mge_screen_reflections* settings) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge_screen_reflections s;
    mge_screen_reflections_default(&s);
    if (!readStruct(settings, s, "mge_screen_reflections")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::ScreenReflectionSettings out;
    out.enabled = settings && s.enabled;
    out.maxDistance = s.max_distance;
    out.maxRoughness = s.max_roughness;
    out.thickness = s.thickness;
    out.intensity = s.intensity;
    out.steps = s.steps;
    app->screenReflections = out;
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
