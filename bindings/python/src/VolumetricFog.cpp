// Volumetric fog for Python (#527), like the C API's VolumetricFog.cpp
#include "App.h"
#include "RenderSetup.h"

#include <tuple>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        using Cells = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
        glm::uvec3 toVec(const Cells& c) {
            return {std::get<0>(c), std::get<1>(c), std::get<2>(c)};
        }
    } // namespace

    void addFogMethods(nb::class_<PyRenderer>& cls) {
        cls.def(
            "set_volumetric_fog",
            [](PyRenderer& r, const std::optional<mge::VolumetricFogSettings>& settings) {
                r.app().scene().setVolumetricFog(settings);
            },
            nb::arg("settings").none(),
            "Fog with shafts of light, on everything that is drawn in 3D. None turns it off, as it is at "
            "first.");
    }

    void initVolumetricFog(nb::module_& m) {
        using F = mge::VolumetricFogSettings;
        const F d;
        nb::class_<F>(m, "VolumetricFog")
            .def(
                "__init__",
                [](F* self, bool enabled, float density, const glm::vec3& color, float anisotropy, float sun,
                   float localLights, float ambient, float baseHeight, float heightFalloff, float distance,
                   float noise, float noiseSize, const glm::vec3& wind, const Cells& cells,
                   std::uint32_t samples) {
                    new (self)
                        F{enabled,       density,  color, anisotropy, sun,  localLights,  ambient, baseHeight,
                          heightFalloff, distance, noise, noiseSize,  wind, toVec(cells), samples};
                },
                nb::arg("enabled") = true, nb::arg("density") = d.density, nb::arg("color") = d.color,
                nb::arg("anisotropy") = d.anisotropy, nb::arg("sun") = d.sun,
                nb::arg("local_lights") = d.localLights, nb::arg("ambient") = d.ambient,
                nb::arg("base_height") = d.baseHeight, nb::arg("height_falloff") = d.heightFalloff,
                nb::arg("distance") = d.distance, nb::arg("noise") = d.noise,
                nb::arg("noise_size") = d.noiseSize, nb::arg("wind") = d.wind,
                nb::arg("cells") = Cells(d.cells.x, d.cells.y, d.cells.z), nb::arg("samples") = d.samples,
                "For Renderer.set_volumetric_fog. Fog with a body: the sun, through its shadows, and the "
                "local "
                "lights are seen in it as shafts and halos. The fog of Lighting is a colour that grows with "
                "distance; both can be on.")
            .def_rw("enabled", &F::enabled)
            .def_rw("density", &F::density, "Of the light that is lost in each metre.")
            .def_rw("color", &F::color, "Of the light that it sends on; darker: smoke.")
            .def_rw("anisotropy", &F::anisotropy,
                    "0: to all sides; towards 1: on ahead, a glow around the sun.")
            .def_rw("sun", &F::sun, "How much of the sun is seen in it.")
            .def_rw("local_lights", &F::localLights, "How much of the local lights is seen in it.")
            .def_rw("ambient", &F::ambient, "How much of the ambient light is seen in it.")
            .def_rw("base_height", &F::baseHeight, "Up to there it is this dense, in metres.")
            .def_rw("height_falloff", &F::heightFalloff,
                    "Above, times exp(-falloff * metres). 0: the same everywhere.")
            .def_rw("distance", &F::distance, "In metres. What is farther away gets the fog up to there.")
            .def_rw("noise", &F::noise, "Banks of fog. 0: even; 1: with holes.")
            .def_rw("noise_size", &F::noiseSize, "In metres.")
            .def_rw("wind", &F::wind, "Moves the banks, in metres per second.")
            .def_prop_rw(
                "cells", [](const F& f) { return Cells(f.cells.x, f.cells.y, f.cells.z); },
                [](F& f, const Cells& c) { f.cells = toVec(c); }, "Across, up and into the picture.")
            .def_rw("samples", &F::samples, "In each cell, up to 16: more for thin shafts.");
    }

} // namespace mge::python
