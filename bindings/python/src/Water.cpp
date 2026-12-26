// Water, reflection probes and reflections of what is in view for Python (#526), like the C API's Water.cpp
#include "App.h"
#include "RenderSetup.h"

#include <mge/core/ReflectionProbe.h>

#include <utility>

namespace mge::python {

    namespace nb = nanobind;

    void PyScenePass::drawWater(std::shared_ptr<PyMesh> mesh, const glm::mat4& model,
                                const mge::WaterMaterial& water, double time) {
        if (m_app->gpu() && m_app->gpu()->frame())
            m_waters.push_back({std::move(mesh), model, water, time, drawLayers});
    }

    void PyScenePass::updateReflections(
        const mge::SceneFrame& scene,
        const std::function<void(mge::MeshRenderer&, const mge::SceneView&)>& draw,
        const std::function<void(mge::ShadowPass&, const mge::SceneView&)>& castShadows) {
        m_meshRenderer->setScreenReflections(m_screenReflections);
        mge::Registry& registry = m_app->world().registry();
        bool any = false;
        registry.each<mge::ReflectionProbe>([&](mge::Entity, const mge::ReflectionProbe&) { any = true; });
        if (any && !m_probes) m_probes = std::make_unique<mge::ReflectionProbes>(m_app->gpu()->device());
        if (any) {
            m_probes->shadows = m_shadowSettings;
            m_probes->update(*m_meshRenderer, scene, registry, draw, castShadows);
        }
        m_meshRenderer->setReflectionProbes(any ? m_probes.get() : nullptr);
    }

    // --- Bindings ---

    void addWaterMethods(nb::class_<PyRenderer>& cls) {
        const auto scene = [](PyRenderer& r) -> PyScenePass& { return r.app().scene(); };
        cls.def(
               "draw_water",
               [scene](PyRenderer& r, std::shared_ptr<PyMesh> mesh, const mge::WaterMaterial& water,
                       double time,
                       const glm::mat4& model) { scene(r).drawWater(std::move(mesh), model, water, time); },
               nb::arg("mesh"), nb::arg("water"), nb::arg("time"), nb::arg("model") = glm::mat4(1.0f),
               "In on_render, like draw_mesh, but after everything opaque. The mesh is flat, with vertices "
               "every metre or so if the waves should be seen: create_plane with columns and rows. time: in "
               "seconds, such as app.time.elapsed. What is under it is bent and dimmed only with set_post, "
               "also "
               "with every effect off.")
            .def(
                "set_screen_reflections",
                [scene](PyRenderer& r, const std::optional<mge::ScreenReflectionSettings>& settings) {
                    scene(r).setScreenReflections(settings);
                },
                nb::arg("settings").none(),
                "Reflections of what the camera sees, on smooth glTF models and terrain with pbr. None turns "
                "them off, as they are at first. They need set_post, also with every effect off.")
            .def(
                "refresh_probes", [scene](PyRenderer& r) { scene(r).refreshProbes(); },
                "Takes the pictures of all ReflectionProbes again, after the light or the scene changed.");
    }

    void initWater(nb::module_& m) {
        using W = mge::WaterMaterial;
        const W d;
        nb::class_<W>(m, "Water")
            .def(
                "__init__",
                [](W* self, float waveHeight, float waveLength, float waveSpeed,
                   const glm::vec2& waveDirection, float waveSpread, const glm::vec3& color,
                   const glm::vec3& absorption, float refraction, float ripples, float rippleSize,
                   float roughness, float reflection, bool screenReflections, const glm::vec3& foamColor,
                   float foam) {
                    new (self) W{{waveHeight, waveLength, waveSpeed, waveDirection, waveSpread},
                                 color,
                                 absorption,
                                 refraction,
                                 ripples,
                                 rippleSize,
                                 roughness,
                                 reflection,
                                 screenReflections,
                                 foamColor,
                                 foam};
                },
                nb::arg("wave_height") = d.waves.height, nb::arg("wave_length") = d.waves.length,
                nb::arg("wave_speed") = d.waves.speed, nb::arg("wave_direction") = d.waves.direction,
                nb::arg("wave_spread") = d.waves.spread, nb::arg("color") = d.color,
                nb::arg("absorption") = d.absorption, nb::arg("refraction") = d.refraction,
                nb::arg("ripples") = d.ripples, nb::arg("ripple_size") = d.rippleSize,
                nb::arg("roughness") = d.roughness, nb::arg("reflection") = d.reflection,
                nb::arg("screen_reflections") = d.screenReflections, nb::arg("foam_color") = d.foamColor,
                nb::arg("foam") = d.foam,
                "A surface of water, for Renderer.draw_water: waves that move, what is under it bent and "
                "dimmed with the depth, foam where it is shallow, and reflections.")
            .def_prop_rw(
                "wave_height", [](const W& w) { return w.waves.height; },
                [](W& w, float v) { w.waves.height = v; },
                "From the calm level to the highest crest, in metres. 0: calm.")
            .def_prop_rw(
                "wave_length", [](const W& w) { return w.waves.length; },
                [](W& w, float v) { w.waves.length = v; }, "Of the longest waves, from crest to crest.")
            .def_prop_rw(
                "wave_speed", [](const W& w) { return w.waves.speed; },
                [](W& w, float v) { w.waves.speed = v; }, "Times that of real waves of these lengths.")
            .def_prop_rw(
                "wave_direction", [](const W& w) { return w.waves.direction; },
                [](W& w, const glm::vec2& v) { w.waves.direction = v; }, "Where they go to, in x and z.")
            .def_prop_rw(
                "wave_spread", [](const W& w) { return w.waves.spread; },
                [](W& w, float v) { w.waves.spread = v; },
                "0: all of them the same way; 1: up to 60 degrees to the sides.")
            .def_rw("color", &W::color, "Light that deep water gives back.")
            .def_rw("absorption", &W::absorption,
                    "Of the light of what is under it, lost per metre. 0: like glass.")
            .def_rw("refraction", &W::refraction, "How much the waves bend what is under it. 0: not at all.")
            .def_rw("ripples", &W::ripples, "Strength of the small waves that only the light shows.")
            .def_rw("ripple_size", &W::rippleSize, "Of the largest of them, in metres.")
            .def_rw("roughness", &W::roughness, "Small for a small sharp sun.")
            .def_rw("reflection", &W::reflection, "How much is mirrored.")
            .def_rw("screen_reflections", &W::screenReflections, "Also what else is in view.")
            .def_rw("foam_color", &W::foamColor)
            .def_rw("foam", &W::foam, "Where the water is less deep than this, in metres. 0: none.")
            .def(
                "height_at",
                [](const W& w, float x, float z, double time) {
                    return mge::waterHeight(w.waves, {x, z}, time);
                },
                nb::arg("x"), nb::arg("z"), nb::arg("time"),
                "Above the calm level at x, z in the world: for what floats on it or dives.")
            .def(
                "normal_at",
                [](const W& w, float x, float z, double time) {
                    return mge::waterNormal(w.waves, {x, z}, time);
                },
                nb::arg("x"), nb::arg("z"), nb::arg("time"));

        using P = mge::ReflectionProbe;
        const P p;
        nb::class_<P>(m, "ReflectionProbe")
            .def(
                "__init__",
                [](P* self, const glm::vec3& size, const glm::vec3& offset, float blend, float intensity,
                   float diffuse, bool boxProjection, bool enabled, std::uint32_t layers) {
                    new (self) P{size, offset, blend, intensity, diffuse, boxProjection, enabled, layers, 0};
                },
                nb::arg("size") = p.size, nb::arg("offset") = p.offset, nb::arg("blend") = p.blend,
                nb::arg("intensity") = p.intensity, nb::arg("diffuse") = p.diffuse,
                nb::arg("box_projection") = p.boxProjection, nb::arg("enabled") = p.enabled,
                nb::arg("layers") = p.layers,
                "Component: what the place looks like from here, in all directions, for the glTF models, "
                "terrain with pbr and water in its box. The picture is taken by itself, and again when the "
                "entity moves or revision changes. Give a room a box that ends at the walls; smaller probes "
                "cover larger ones.")
            .def_rw("size", &P::size, "The box is around the entity's Transform.")
            .def_rw("offset", &P::offset, "From the middle of the box to where the picture is taken.")
            .def_rw("blend", &P::blend, "Outside of the box it fades over this many metres.")
            .def_rw("intensity", &P::intensity)
            .def_rw("diffuse", &P::diffuse, "0 to 1: how much it also replaces the ambient light.")
            .def_rw("box_projection", &P::boxProjection,
                    "False: as if everything were far away, such as outside.")
            .def_rw("enabled", &P::enabled)
            .def_rw("layers", &P::layers,
                    "Of Renderer.draw_layers: what is in the picture. Leave out what moves.")
            .def_rw("revision", &P::revision, "Change it to have the picture taken again.");

        using S = mge::ScreenReflectionSettings;
        const S s;
        nb::class_<S>(m, "ScreenReflections")
            .def(
                "__init__",
                [](S* self, bool enabled, float maxDistance, float maxRoughness, float thickness,
                   float intensity, int steps) {
                    new (self) S{enabled, maxDistance, maxRoughness, thickness, intensity, steps};
                },
                nb::arg("enabled") = true, nb::arg("max_distance") = s.maxDistance,
                nb::arg("max_roughness") = s.maxRoughness, nb::arg("thickness") = s.thickness,
                nb::arg("intensity") = s.intensity, nb::arg("steps") = s.steps,
                "For Renderer.set_screen_reflections. They show the frame before, and only what is in it: a "
                "probe or the sky fills in the rest.")
            .def_rw("enabled", &S::enabled)
            .def_rw("max_distance", &S::maxDistance, "How far away a surface sees something, in metres.")
            .def_rw("max_roughness", &S::maxRoughness, "Rougher surfaces don't have them.")
            .def_rw("thickness", &S::thickness, "How far behind something a ray still hits it, in metres.")
            .def_rw("intensity", &S::intensity, "1: they replace the other reflections.")
            .def_rw("steps", &S::steps, "Along each ray, up to 256.");
    }

} // namespace mge::python
