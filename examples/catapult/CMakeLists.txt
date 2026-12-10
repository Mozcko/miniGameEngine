# Catapult (#222): bodies and a motorised hinge on mge_jolt throw a stone at a tower of crates.
# Built with -DMGE_WITH_JOLT=ON. The scene is headless and tested in tests/examples/test_catapult.cpp.
add_library(catapult_logic STATIC Catapult.h Catapult.cpp)
target_link_libraries(catapult_logic PUBLIC mge_jolt)
target_include_directories(catapult_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(catapult_logic)

mge_add_game(catapult
    SOURCES CatapultApp.cpp
    LIBRARIES catapult_logic
    MODULES platform gpu graphics
    SMOKE_FRAMES 120)
# The smoke run also fires (after one second) so the throw itself runs on the GPU path
set_property(TEST "smoke: catapult offscreen 120 frames" APPEND PROPERTY ENVIRONMENT "CATAPULT_AUTOFIRE=1")
