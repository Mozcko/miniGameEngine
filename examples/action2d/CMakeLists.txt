# 2D action-platformer vertical slice (#226): five rooms, a dash that opens a gate, walkers, flyers, a mini-boss,
# save points; procedural sprites, particles, camera shake, hit-stop, map and pause menu. Zero assets.
add_library(action2d_logic STATIC Action2D.h Action2D.cpp)
target_link_libraries(action2d_logic PUBLIC mge_core mge_physics)
target_include_directories(action2d_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(action2d_logic)

mge_add_game(action2d
    SOURCES Action2DApp.cpp
    LIBRARIES action2d_logic
    MODULES platform gpu graphics audio ui
    SMOKE_FRAMES 120)

# Smoke tests in the game and on the map / pause screens (ACTION2D_START); any ERROR fails
if(MGE_BUILD_TESTS)
    foreach(start play map pause)
        add_test(NAME "smoke: action2d offscreen 120 frames (${start})" COMMAND action2d
                 WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        set_tests_properties("smoke: action2d offscreen 120 frames (${start})" PROPERTIES
            TIMEOUT 120 LABELS gpu FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
            ENVIRONMENT "MGE_MAX_FRAMES=120;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ACTION2D_START=${start};MGE_USER_DATA_DIR=${CMAKE_BINARY_DIR}/tests/action2d-data;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    endforeach()
endif()
