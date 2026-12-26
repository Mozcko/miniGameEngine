// NOLINTBEGIN(readability-identifier-naming)
// C API: sprites and 2D lights (#529)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>
#include <mge/procgen/TextureGen.h>

#include <cmath>
#include <cstring>

struct mge_lighting2d {
    mge::Lighting2D lighting;
    std::vector<glm::vec2> points; // Scratch
};

extern "C" {

void mge_sprite_default(mge_sprite* sprite) {
    if (!sprite) return;
    std::memset(sprite, 0, sizeof(*sprite));
    sprite->struct_size = sizeof(*sprite);
    sprite->size[0] = sprite->size[1] = 32.0f;
    sprite->pivot[0] = sprite->pivot[1] = 0.5f;
    sprite->uv_max[0] = sprite->uv_max[1] = 1.0f;
    for (float& channel : sprite->tint) channel = 1.0f;
}

mge_result mge_ui_sprite(mge_app* app, mge_texture* texture, const mge_sprite* sprite) {
    if (!app || !texture || !sprite) return MGE_ERROR_INVALID_ARGUMENT;
    mge_sprite s;
    mge_sprite_default(&s);
    if (!mge::c_impl::readStruct(*sprite, s, "mge_sprite")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!app->uiRenderer || !texture->alive) return MGE_OK; // Headless, or still loading
    mge::SpriteDraw draw;
    draw.position = glm::make_vec2(s.position);
    draw.size = glm::make_vec2(s.size);
    draw.pivot = glm::make_vec2(s.pivot);
    draw.rotation = s.rotation;
    draw.uvMin = glm::make_vec2(s.uv_min);
    draw.uvMax = glm::make_vec2(s.uv_max);
    draw.tint = glm::make_vec4(s.tint);
    draw.flipX = s.flip_x;
    draw.flipY = s.flip_y;
    draw.nearest = s.nearest;
    if (s.normal_map && s.normal_map->alive) draw.normalMap = &s.normal_map->gpu();
    app->uiRenderer->sprite(&texture->gpu(), draw);
    return MGE_OK;
}

mge_texture* mge_texture_create_normal_map(mge_app* app, int width, int height, const uint8_t* pixels,
                                           float strength) {
    if (!app || width <= 0 || height <= 0 || !pixels) return nullptr;
    const std::size_t bytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    const mge::Image normals = mge::texgen::normalMap(
        mge::Image::fromPixels(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                               std::vector<std::uint8_t>(pixels, pixels + bytes)),
        strength);
    return mge_texture_create_rgba(app, width, height, normals.data());
}

void mge_light2d_default(mge_light2d* light) {
    if (!light) return;
    const mge::Light2D d;
    std::memset(light, 0, sizeof(*light));
    light->struct_size = sizeof(*light);
    for (int i = 0; i < 3; i++) light->color[i] = d.color[i];
    light->intensity = d.intensity;
    light->range = d.range;
    light->height = d.height;
    light->inner_angle = d.innerAngle;
    light->outer_angle = d.outerAngle;
    light->softness = d.softness;
    light->casts_shadow = d.castsShadow;
}

mge_lighting2d* mge_lighting2d_create(void) {
    return new mge_lighting2d();
}

void mge_lighting2d_destroy(mge_lighting2d* lighting) {
    delete lighting;
}

mge_result mge_lighting2d_set_ambient(mge_lighting2d* lighting, const float ambient[3]) {
    if (!lighting || !ambient) return MGE_ERROR_INVALID_ARGUMENT;
    lighting->lighting.ambient = glm::make_vec3(ambient);
    return MGE_OK;
}

mge_result mge_lighting2d_set_depth(mge_lighting2d* lighting, float depth) {
    if (!lighting || !(depth >= 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    lighting->lighting.depth = depth;
    return MGE_OK;
}

void mge_lighting2d_clear(mge_lighting2d* lighting) {
    if (lighting) lighting->lighting.clear();
}

mge_result mge_lighting2d_add_light(mge_lighting2d* lighting, const mge_light2d* light, float x, float y,
                                    float direction) {
    if (!lighting || !light) return MGE_ERROR_INVALID_ARGUMENT;
    mge_light2d l;
    mge_light2d_default(&l);
    if (!mge::c_impl::readStruct(*light, l, "mge_light2d")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Light2D out;
    out.color = glm::make_vec3(l.color);
    out.intensity = l.intensity;
    out.range = l.range;
    out.height = l.height;
    out.innerAngle = l.inner_angle;
    out.outerAngle = l.outer_angle;
    out.softness = l.softness;
    out.castsShadow = l.casts_shadow;
    lighting->lighting.add(out, {x, y}, direction);
    return MGE_OK;
}

mge_result mge_lighting2d_add_occluder(mge_lighting2d* lighting, const float* points, int32_t count,
                                       bool closed) {
    if (!lighting || !points || count < 2) return MGE_ERROR_INVALID_ARGUMENT;
    lighting->points.clear();
    for (int32_t i = 0; i < count; i++)
        lighting->points.push_back(glm::make_vec2(points + std::ptrdiff_t{i} * 2));
    lighting->lighting.addOccluder(lighting->points.data(), lighting->points.size(), closed);
    return MGE_OK;
}

mge_result mge_lighting2d_add_tiles(mge_lighting2d* lighting, const uint8_t* solid, int32_t width,
                                    int32_t height, const float tile_size[2], const float origin[2]) {
    if (!lighting || !solid || !tile_size || width <= 0 || height <= 0 || !(tile_size[0] > 0.0f) ||
        !(tile_size[1] > 0.0f))
        return MGE_ERROR_INVALID_ARGUMENT;
    lighting->lighting.addTiles(
        {0, 0}, {width - 1, height - 1}, glm::make_vec2(tile_size),
        [&](const glm::ivec2& t) {
            return t.x >= 0 && t.y >= 0 && t.x < width && t.y < height &&
                   solid[static_cast<std::size_t>(t.y) * static_cast<std::size_t>(width) +
                         static_cast<std::size_t>(t.x)] != 0;
        },
        origin ? glm::make_vec2(origin) : glm::vec2(0.0f));
    return MGE_OK;
}

mge_result mge_lighting2d_build(mge_lighting2d* lighting, const float min[2], const float max[2]) {
    if (!lighting || !min || !max) return MGE_ERROR_INVALID_ARGUMENT;
    lighting->lighting.build({glm::make_vec2(min), glm::make_vec2(max)});
    return MGE_OK;
}

mge_result mge_lighting2d_light_at(const mge_lighting2d* lighting, float x, float y, float out[3]) {
    if (!lighting || !out) return MGE_ERROR_INVALID_ARGUMENT;
    const glm::vec3 light = lighting->lighting.lightAt({x, y});
    for (int i = 0; i < 3; i++) out[i] = light[i];
    return MGE_OK;
}

mge_result mge_ui_set_lighting2d(mge_app* app, mge_lighting2d* lighting, const mge_camera2d* camera) {
    if (!app || !lighting) return MGE_ERROR_INVALID_ARGUMENT;
    if (!app->uiRenderer) return MGE_OK; // Headless
    mge::Camera2D view;
    view.viewport = app->uiRenderer->size();
    view.position = view.viewport * 0.5f;
    app->uiRenderer->setLighting(lighting->lighting, camera ? camera->camera : view, &app->app->jobs());
    return MGE_OK;
}

void mge_ui_set_lit(mge_app* app, bool lit) {
    if (app && app->uiRenderer) app->uiRenderer->setLit(lit);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
