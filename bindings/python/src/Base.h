#pragma once

#include <nanobind/nanobind.h>
#include <nanobind/operators.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/tuple.h>
#include <nanobind/stl/unique_ptr.h>
#include <nanobind/stl/unordered_map.h>
#include <nanobind/stl/vector.h>
#include <nanobind/trampoline.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <stdexcept>
#include <string>

// What every binding file needs, without engine modules: Jolt.cpp can't include Common.h, because mge_physics
// and mge_jolt both define mge::ShapeType.
namespace mge {
    class Registry;
    struct Entity;
} // namespace mge

namespace mge::python {

    // Custom engine exception in Python
    class EngineError : public std::runtime_error {
    public:
        using std::runtime_error::runtime_error;
    };

    void initMath(nanobind::module_& m);
    void initEcs(nanobind::module_& m);
    void initApp(nanobind::module_& m);
    void initRender(nanobind::module_& m);
    void initAudio(nanobind::module_& m);
    void initVoxel(nanobind::module_& m);
    void initDialogue(nanobind::module_& m);
    void initFx(nanobind::module_& m);
    void initCameras(nanobind::module_& m);
    void initNav(nanobind::module_& m);
    void initWorlds(nanobind::module_& m);
    void initRenderSetup(nanobind::module_& m);
    void initViews(nanobind::module_& m);
    void initWater(nanobind::module_& m);
    void initVolumetricFog(nanobind::module_& m);
    void initLighting2D(nanobind::module_& m);
    void initCrashReports(nanobind::module_& m);
    void initReplays(nanobind::module_& m);
    void initTouch(nanobind::module_& m);
    void initAccessibility(nanobind::module_& m);
    void initFonts(nanobind::module_& m);
    void initVideos(nanobind::module_& m);
    void initRigs(nanobind::module_& m);
    void initServices(nanobind::module_& m);
    void initModels(nanobind::module_& m);
    void initParticles(nanobind::module_& m);
    void initUi(nanobind::module_& m);
    void initNet(nanobind::module_& m);
    void initJolt(nanobind::module_& m);
    void initPhysics(nanobind::module_& m);
    void initPhysics2D(nanobind::module_& m);
    void initVehicles(nanobind::module_& m);
    void initSoftBodies(nanobind::module_& m);
    void initAbilities(nanobind::module_& m);
    void initItems(nanobind::module_& m);
    void initQuests(nanobind::module_& m);
    void initStrategy(nanobind::module_& m);
    void initTerrain(nanobind::module_& m);
    void initAttributes(nanobind::module_& m);

    // The registry of a Python World and the engine entity of a Python Entity (TypeError for anything else)
    mge::Registry& registryOf(nanobind::handle world);
    mge::Entity entityOf(nanobind::handle entity);

} // namespace mge::python
