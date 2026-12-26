// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/procgen/MeshOps.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace {

    void track(mge_mesh* mesh) {
        mesh->alive = true;
        mesh->trackerId = mesh->app->gpu->device().tracker().registerResource("GpuMesh", [mesh]() {
            mesh->gpuMesh = mge::GpuMesh{};
            mesh->dynamicMesh = mge::DynamicMesh{};
            mesh->alive = false;
            mesh->app = nullptr;
        });
    }

    mge_mesh* registerMesh(mge_app* app, mge::MeshData meshData) {
        auto* mesh = new mge_mesh();
        mesh->app = app;
        mesh->cpuMesh = std::move(meshData);
        mesh->alive = false;

        if (app && app->gpu) {
            mesh->gpuMesh = app->gpu->device().uploadMesh(mesh->cpuMesh);
            if (!mesh->gpuMesh.empty()) track(mesh);
        }
        return mesh;
    }

} // namespace

extern "C" {

mge_mesh* mge_mesh_create_cube(mge_app* app, float size) {
    return registerMesh(app, mge::primitives::box(glm::vec3(size)));
}

mge_mesh* mge_mesh_create_sphere(mge_app* app, float radius, int rings, int sectors) {
    (void)rings;
    (void)sectors;
    return registerMesh(app, mge::primitives::icosphere(radius, 2));
}

mge_mesh* mge_mesh_create_plane(mge_app* app, float width, float depth) {
    return registerMesh(app, mge::primitives::plane(width, depth));
}

mge_mesh* mge_mesh_create_grid(mge_app* app, float width, float depth, int columns, int rows) {
    return registerMesh(
        app, mge::primitives::plane(width, depth, std::clamp(columns, 1, 1024), std::clamp(rows, 1, 1024)));
}

mge_mesh* mge_mesh_create_cylinder(mge_app* app, float radius, float height, int sectors) {
    return registerMesh(app, mge::primitives::cylinder(radius, height, sectors > 2 ? sectors : 16));
}

mge_mesh* mge_mesh_upload(mge_app* app, const float* vertices, size_t vertex_count, const uint32_t* indices,
                          size_t index_count) {
    std::vector<glm::vec3> positions;
    if (vertices && vertex_count > 0) {
        positions.reserve(vertex_count);
        for (size_t i = 0; i < vertex_count; ++i) {
            positions.emplace_back(vertices[i * 3], vertices[i * 3 + 1], vertices[i * 3 + 2]);
        }
    }
    std::vector<uint32_t> triangles;
    if (indices && index_count > 0) {
        triangles.assign(indices, indices + index_count);
    }
    return registerMesh(app, mge::meshFromTriangles(std::move(positions), std::move(triangles)));
}

mge_mesh* mge_mesh_create_dynamic(mge_app* app) {
    auto* mesh = new mge_mesh();
    mesh->app = app;
    mesh->dynamic = true;
    if (app && app->gpu) track(mesh);
    return mesh;
}

void mge_mesh_destroy(mge_mesh* mesh) {
    if (!mesh) return;
    if (mesh->alive && mesh->app) {
        if (mesh->app->gpu) {
            mesh->app->gpu->device().tracker().unregisterResource(mesh->trackerId);
        }
    }
    mesh->gpuMesh = mge::GpuMesh{};
    mesh->alive = false;
    mesh->app = nullptr;
    delete mesh;
}
}

extern "C" {

namespace {
    // A cached 1×1 texture of the colour (RGB; alpha is ignored: the draw is opaque). White = no texture.
    const mge::Texture2D* tintTexture(mge_app& app, const float color[4]) {
        if (!color) return nullptr;
        std::uint8_t rgba[4] = {255, 255, 255, 255};
        for (int i = 0; i < 3; ++i)
            rgba[i] = static_cast<std::uint8_t>(std::lround(std::clamp(color[i], 0.0f, 1.0f) * 255.0f));
        if (rgba[0] == 255 && rgba[1] == 255 && rgba[2] == 255) return nullptr;
        const std::uint32_t key = rgba[0] | (rgba[1] << 8) | (rgba[2] << 16);
        auto it = app.tintTextures.find(key);
        if (it == app.tintTextures.end()) {
            it = app.tintTextures.emplace(key, mge::Texture2D::fromPixels(app.gpu->device(), 1, 1, rgba))
                     .first;
        }
        return it->second ? &it->second : nullptr;
    }

    void drawMesh(mge_app* app, mge_mesh* mesh, const float model[16], mge_texture* texture,
                  const float color[4]) {
        if (!app || !mesh || !mesh->alive || !app->gpu || !app->meshRenderer || !app->gpu->frame()) return;
        if (texture && !texture->alive) texture = nullptr;
        const mge::Texture2D* tint = texture ? nullptr : tintTexture(*app, color);
        const glm::mat4 modelMat = model ? glm::make_mat4(model) : glm::mat4(1.0f);
        // Drawn at the end of on_render, for each view and after its shadows (#381, #528)
        app->drawList.push_back({mesh, modelMat, texture, tint, app->drawLayers});
    }
} // namespace

void mge_renderer_draw_mesh(mge_app* app, mge_mesh* mesh, const float model[16], const float color[4]) {
    drawMesh(app, mesh, model, nullptr, color);
}

void mge_renderer_draw_textured(mge_app* app, mge_mesh* mesh, const float model[16], mge_texture* texture) {
    drawMesh(app, mesh, model, texture, nullptr);
}

void mge_renderer_set_lighting(mge_app* app, const mge_lighting* lighting) {
    if (!app || !lighting) return;
    app->currentLighting.sunDirection =
        glm::normalize(glm::vec3(lighting->sun_dir[0], lighting->sun_dir[1], lighting->sun_dir[2]));
    app->currentLighting.sunColor =
        glm::vec3(lighting->sun_color[0], lighting->sun_color[1], lighting->sun_color[2]) *
        lighting->sun_intensity;
    app->currentLighting.skyAmbient =
        glm::vec3(lighting->sky_ambient[0], lighting->sky_ambient[1], lighting->sky_ambient[2]);
    app->currentLighting.groundAmbient =
        glm::vec3(lighting->ground_ambient[0], lighting->ground_ambient[1], lighting->ground_ambient[2]);
    app->currentLighting.fogColor =
        glm::vec3(lighting->fog_color[0], lighting->fog_color[1], lighting->fog_color[2]);
    app->currentLighting.fog = (lighting->fog_density > 0.0f);
    if (lighting->fog_density > 0.0f) {
        app->currentLighting.fogEnd = 1.0f / lighting->fog_density;
        app->currentLighting.fogStart = app->currentLighting.fogEnd * 0.4f;
    }
}

void mge_renderer_set_camera(mge_app* app, const float view[16], const float proj[16]) {
    if (!app) return;
    if (view) app->viewMatrix = glm::make_mat4(view);
    if (proj) app->projMatrix = glm::make_mat4(proj);
    app->customCamera = true;
}

void mge_sky_set_time_of_day(mge_app* app, float hour) {
    if (!app) return;
    app->dayNight.hour = hour;
}

void mge_sky_advance_time(mge_app* app, float hours) {
    if (!app) return;
    app->dayNight.advance(hours * app->dayNight.dayLengthSeconds / 24.0f); // advance() takes seconds
}

/* --- 2D UI & Text --- */
void mge_ui_rect(mge_app* app, float x, float y, float w, float h, const float color[4]) {
    if (!app || !app->uiRenderer) return;
    glm::vec4 col = color ? glm::make_vec4(color) : glm::vec4(1.0f);
    app->uiRenderer->rect(glm::vec2(x, y), glm::vec2(w, h), col);
}

void mge_ui_rect_outline(mge_app* app, float x, float y, float w, float h, const float color[4],
                         float thickness) {
    if (!app || !app->uiRenderer) return;
    glm::vec4 col = color ? glm::make_vec4(color) : glm::vec4(1.0f);
    app->uiRenderer->rectOutline(glm::vec2(x, y), glm::vec2(w, h), col, thickness > 0.0f ? thickness : 1.0f);
}

void mge_ui_line(mge_app* app, float x0, float y0, float x1, float y1, const float color[4],
                 float thickness) {
    if (!app || !app->uiRenderer) return;
    glm::vec4 col = color ? glm::make_vec4(color) : glm::vec4(1.0f);
    app->uiRenderer->line(glm::vec2(x0, y0), glm::vec2(x1, y1), col, thickness > 0.0f ? thickness : 1.0f);
}

void mge_ui_text(mge_app* app, float x, float y, const char* text, float scale, const float color[4]) {
    if (!app || !app->uiRenderer || !text) return;
    glm::vec4 col = color ? glm::make_vec4(color) : glm::vec4(1.0f);
    app->uiRenderer->text(glm::vec2(x, y), text, col, scale > 0.0f ? scale : 1.0f);
}

mge_texture* mge_texture_create_rgba(mge_app* app, int width, int height, const uint8_t* pixels) {
    if (!app || !app->gpu || width <= 0 || height <= 0 || !pixels) return nullptr;

    auto* tex = new mge_texture();
    tex->app = app;
    tex->texture = mge::Texture2D::fromPixels(app->gpu->device(), static_cast<uint32_t>(width),
                                              static_cast<uint32_t>(height), pixels);
    tex->alive = static_cast<bool>(tex->texture);

    if (tex->alive) {
        tex->trackerId = app->gpu->device().tracker().registerResource("Texture2D", [tex]() {
            tex->texture = mge::Texture2D{};
            tex->alive = false;
            tex->app = nullptr;
        });
    }
    return tex;
}

void mge_texture_destroy(mge_texture* texture) {
    if (!texture) return;
    if (texture->app) { // Still loading (#381): its decode finishes on the worker and is dropped
        auto& pending = texture->app->pendingTextures;
        const auto it = std::find_if(pending.begin(), pending.end(),
                                     [&](const mge_app::PendingTexture& p) { return p.texture == texture; });
        if (it != pending.end()) {
            pending.erase(it);
            ++texture->app->assetProgress.completed;
            ++texture->app->assetProgress.failed;
        }
    }
    if (texture->alive && texture->app) {
        if (texture->app->gpu) {
            texture->app->gpu->device().tracker().unregisterResource(texture->trackerId);
        }
    }
    if (texture->app) { // Views of this frame that draw into it
        auto& views = texture->app->views;
        views.erase(std::remove_if(views.begin(), views.end(),
                                   [&](const mge_view& view) { return view.target == texture; }),
                    views.end());
    }
    delete texture;
}

void mge_ui_image(mge_app* app, mge_texture* texture, float x, float y, float w, float h,
                  const float color[4]) {
    if (!app || !app->uiRenderer || !texture || !texture->alive) return;
    glm::vec4 col = color ? glm::make_vec4(color) : glm::vec4(1.0f);
    app->uiRenderer->image(&texture->gpu(), glm::vec2(x, y), glm::vec2(w, h), glm::vec2(0.0f),
                           glm::vec2(1.0f), col);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
