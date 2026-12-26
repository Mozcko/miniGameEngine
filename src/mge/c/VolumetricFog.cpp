// NOLINTBEGIN(readability-identifier-naming)
// C API: volumetric fog (#527)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <cstring>

extern "C" {

void mge_volumetric_fog_default(mge_volumetric_fog* settings) {
    if (!settings) return;
    const mge::VolumetricFogSettings d;
    std::memset(settings, 0, sizeof(*settings));
    settings->struct_size = sizeof(*settings);
    settings->enabled = true;
    settings->density = d.density;
    settings->anisotropy = d.anisotropy;
    settings->sun = d.sun;
    settings->local_lights = d.localLights;
    settings->ambient = d.ambient;
    settings->base_height = d.baseHeight;
    settings->height_falloff = d.heightFalloff;
    settings->distance = d.distance;
    settings->noise = d.noise;
    settings->noise_size = d.noiseSize;
    settings->samples = d.samples;
    for (int i = 0; i < 3; i++) {
        settings->color[i] = d.color[i];
        settings->wind[i] = d.wind[i];
        settings->cells[i] = d.cells[i];
    }
}

mge_result mge_renderer_set_volumetric_fog(mge_app* app, const mge_volumetric_fog* settings) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge_volumetric_fog s;
    mge_volumetric_fog_default(&s);
    if (settings && !mge::c_impl::readStruct(*settings, s, "mge_volumetric_fog"))
        return MGE_ERROR_INVALID_ARGUMENT;
    mge::VolumetricFogSettings out;
    out.enabled = settings && s.enabled;
    out.density = s.density;
    out.anisotropy = s.anisotropy;
    out.sun = s.sun;
    out.localLights = s.local_lights;
    out.ambient = s.ambient;
    out.baseHeight = s.base_height;
    out.heightFalloff = s.height_falloff;
    out.distance = s.distance;
    out.noise = s.noise;
    out.noiseSize = s.noise_size;
    out.samples = s.samples;
    for (int i = 0; i < 3; i++) {
        out.color[i] = s.color[i];
        out.wind[i] = s.wind[i];
        out.cells[i] = s.cells[i];
    }
    app->volumetricFog = out;
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
