// Sprites and 2D lights for Python (#529), like the C API's Lighting2D.cpp
#include "App.h"
#include "RenderSetup.h"

#include <mge/core/2d/Lighting2D.h>

namespace mge::python {

    namespace nb = nanobind;

    void addLighting2DMethods(nb::class_<PyRenderer>& cls) {
        const mge::SpriteDraw d;
        cls.def(
               "draw_sprite",
               [](PyRenderer& r, const std::shared_ptr<PyTexture2D>& texture, const glm::vec2& position,
                  const glm::vec2& size, const glm::vec2& pivot, float rotation, bool flipX, bool flipY,
                  const glm::vec2& uvMin, const glm::vec2& uvMax, const glm::vec4& tint, bool nearest,
                  const std::shared_ptr<PyTexture2D>& normalMap) {
                   if (!texture || texture->state() != AssetState::Ready)
                       return; // Still loading, or it failed
                   if (!texture->isAlive() ||
                       (normalMap && !normalMap->isAlive() && normalMap->state() == AssetState::Ready))
                       throw EngineError("Cannot draw inert texture: GPU resource was released at shutdown");
                   mge::Renderer2D* ui = r.app().uiRenderer();
                   if (!ui) return;
                   mge::SpriteDraw sprite;
                   sprite.position = position;
                   sprite.size = size;
                   sprite.pivot = pivot;
                   sprite.rotation = rotation;
                   sprite.flipX = flipX;
                   sprite.flipY = flipY;
                   sprite.uvMin = uvMin;
                   sprite.uvMax = uvMax;
                   sprite.tint = tint;
                   sprite.nearest = nearest;
                   if (normalMap && normalMap->isAlive()) sprite.normalMap = &normalMap->texture();
                   ui->sprite(&texture->texture(), sprite);
               },
               nb::arg("texture"), nb::arg("position"), nb::arg("size"), nb::arg("pivot") = d.pivot,
               nb::arg("rotation") = 0.0f, nb::arg("flip_x") = false, nb::arg("flip_y") = false,
               nb::arg("uv_min") = d.uvMin, nb::arg("uv_max") = d.uvMax, nb::arg("tint") = d.tint,
               nb::arg("nearest") = false, nb::arg("normal_map").none() = nb::none(),
               "In on_render, like draw_image. position: of the pivot, in logical pixels. rotation: radians, "
               "clockwise. normal_map: for lights, x to the right of the texture and y to its top.")
            .def(
                "set_lighting_2d",
                [](PyRenderer& r, mge::Lighting2D& lighting, const mge::Camera2D* camera) {
                    mge::Renderer2D* ui = r.app().uiRenderer();
                    if (!ui) return; // Headless
                    mge::Camera2D view;
                    view.viewport = ui->size();
                    view.position = view.viewport * 0.5f;
                    ui->setLighting(lighting, camera ? *camera : view, &r.app().jobs());
                },
                nb::arg("lighting"), nb::arg("camera").none() = nb::none(),
                "In on_render, for what draw_rect, draw_sprite... draw in this frame. camera: the one it is "
                "drawn through; None: the world is the logical pixels of the window.")
            .def(
                "set_lit",
                [](PyRenderer& r, bool lit) {
                    if (mge::Renderer2D* ui = r.app().uiRenderer()) ui->setLit(lit);
                },
                nb::arg("lit"),
                "False: what is drawn in 2D from here on isn't lit, like a HUD. Each frame begins with "
                "True.");
    }

    void initLighting2D(nb::module_& m) {
        const mge::Light2D d;
        nb::class_<mge::Light2D>(m, "Light2D")
            .def(
                "__init__",
                [](mge::Light2D* self, const glm::vec3& color, float intensity, float range, float height,
                   float innerAngle, float outerAngle, float softness, bool castsShadow) {
                    new (self) mge::Light2D{color,      intensity, range,       height, innerAngle,
                                            outerAngle, softness,  castsShadow, true};
                },
                nb::arg("color") = d.color, nb::arg("intensity") = d.intensity, nb::arg("range") = d.range,
                nb::arg("height") = d.height, nb::arg("inner_angle") = d.innerAngle,
                nb::arg("outer_angle") = d.outerAngle, nb::arg("softness") = d.softness,
                nb::arg("casts_shadow") = d.castsShadow,
                "A point light, or a spot with outer_angle below 180, for Lighting2D.add_light. In world "
                "units: "
                "usually pixels.")
            .def_rw("color", &mge::Light2D::color)
            .def_rw("intensity", &mge::Light2D::intensity)
            .def_rw("range", &mge::Light2D::range, "There it ends.")
            .def_rw("height", &mge::Light2D::height,
                    "Over the picture. Lower: normal maps are seen more. 0: they don't count.")
            .def_rw("inner_angle", &mge::Light2D::innerAngle,
                    "Spots: degrees from the direction with all the light.")
            .def_rw("outer_angle", &mge::Light2D::outerAngle,
                    "Where the light of spots ends. 180: a point light.")
            .def_rw("softness", &mge::Light2D::softness, "Of the edges of its shadows, in world units.")
            .def_rw("casts_shadow", &mge::Light2D::castsShadow);

        nb::class_<mge::Lighting2D>(m, "Lighting2D")
            .def(
                "__init__",
                [](mge::Lighting2D* self, const glm::vec3& ambient, float depth) {
                    new (self) mge::Lighting2D();
                    self->ambient = ambient;
                    self->depth = depth;
                },
                nb::arg("ambient") = glm::vec3(0.15f), nb::arg("depth") = 16.0f,
                "Lights and shadows for 2D games, with y down as in Camera2D. Each frame: clear, add what is "
                "there, and Renderer.set_lighting_2d.")
            .def_rw("ambient", &mge::Lighting2D::ambient, "Everywhere, also in shadows.")
            .def_rw("depth", &mge::Lighting2D::depth, "How deep light gets into what stops it.")
            .def("clear", &mge::Lighting2D::clear, "Without lights and shapes.")
            .def("add_light", &mge::Lighting2D::add, nb::arg("light"), nb::arg("position"),
                 nb::arg("direction") = 0.0f,
                 "direction: of spots, in radians; 0 is to the right, and more is clockwise.")
            .def(
                "add_occluder",
                [](mge::Lighting2D& l, const std::vector<glm::vec2>& points, bool closed) {
                    if (points.size() < 2) throw nb::value_error("points: at least 2");
                    l.addOccluder(points.data(), points.size(), closed);
                },
                nb::arg("points"), nb::arg("closed") = true,
                "A shape that light doesn't go through: its corners, or those of a line if it isn't closed.")
            .def(
                "add_tiles",
                [](mge::Lighting2D& l, const std::vector<std::vector<bool>>& solid, const glm::vec2& tileSize,
                   const glm::vec2& origin) {
                    std::size_t width = 0;
                    for (const std::vector<bool>& row : solid) width = std::max(width, row.size());
                    if (width == 0) return;
                    if (!(tileSize.x > 0.0f) || !(tileSize.y > 0.0f))
                        throw nb::value_error("tile_size: above 0");
                    l.addTiles(
                        {0, 0}, glm::ivec2(width, solid.size()) - 1, tileSize,
                        [&](const glm::ivec2& t) {
                            const auto x = static_cast<std::size_t>(t.x);
                            const auto y = static_cast<std::size_t>(t.y);
                            return t.x >= 0 && t.y >= 0 && y < solid.size() && x < solid[y].size() &&
                                   solid[y][x];
                        },
                        origin);
                },
                nb::arg("solid"), nb::arg("tile_size"), nb::arg("origin") = glm::vec2(0.0f),
                "Rows of tiles from the top; those that are True stop light. The first one starts at origin.")
            .def(
                "build",
                [](mge::Lighting2D& l, const glm::vec2& min, const glm::vec2& max) { l.build({min, max}); },
                nb::arg("min"), nb::arg("max"),
                "For light_at without drawing. Renderer.set_lighting_2d does it too, for what is on screen.")
            .def(
                "light_at", [](const mge::Lighting2D& l, const glm::vec2& p) { return l.lightAt(p); },
                nb::arg("point"),
                "The light there, as built, for a surface that faces the camera: is the player in the dark?");
    }

} // namespace mge::python
