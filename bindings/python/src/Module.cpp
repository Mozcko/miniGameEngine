#include "Common.h"

namespace mge::python {

    void registerEngine(nanobind::module_& m) {
        namespace nb = nanobind;

        // Engine runtime exception
        nb::exception<EngineError>(m, "EngineError", PyExc_RuntimeError);

        initMath(m);
        initPhysics(m);
        initPhysics2D(m);
        initVehicles(m);
        initSoftBodies(m);
        initAttributes(m);
        initAbilities(m);
        initItems(m);
        initQuests(m);
        initReplays(m);
        initTouch(m);
        initAccessibility(m);
        initStrategy(m);
        initTerrain(m);
        initEcs(m);
        initRenderSetup(m);
        initViews(m);
        initWater(m);
        initVolumetricFog(m);
        initLighting2D(m);
        initCrashReports(m);
        initFonts(m);
        initVideos(m);
        initRigs(m);
        initServices(m);
        initRender(m);
        initAudio(m);
        initVoxel(m);
        initDialogue(m);
        initFx(m);
        initCameras(m);
        initNav(m);
        initWorlds(m);
        initModels(m);
        initParticles(m);
        initUi(m);
        initNet(m);
        initJolt(m);
        initApp(m);
    }

} // namespace mge::python

NB_MODULE(_mge, m) {
    m.doc() = "miniGameEngine Python bindings via nanobind";
    mge::python::registerEngine(m);
}
