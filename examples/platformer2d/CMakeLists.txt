# Minimal 2D platformer (#45): tests the 2D path (Renderer2D, input, audio) with the ASCII levels in
# assets/levels and the WAVs in assets/sounds. The logic (levels + physics) is headless and has tests.
add_library(platformer2d_logic STATIC Level.h Level.cpp Platformer.h Platformer.cpp)
target_link_libraries(platformer2d_logic PUBLIC mge_core mge_physics)
target_include_directories(platformer2d_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(platformer2d_logic)

# Rendering with Renderer2D (also used by a render test)
add_library(platformer2d_view STATIC PlatformerView.h PlatformerView.cpp)
target_link_libraries(platformer2d_view PUBLIC platformer2d_logic mge_graphics)
mge_set_warnings(platformer2d_view)

mge_add_game(platformer2d
    SOURCES Platformer2D.cpp
    LIBRARIES platformer2d_view
    SMOKE_FRAMES 120)

# Same smoke test with WAVs (both sound paths keep working)
if(MGE_BUILD_TESTS)
    add_test(NAME "smoke: platformer2d offscreen 120 frames (WAV sounds)" COMMAND platformer2d
             WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    set_tests_properties("smoke: platformer2d offscreen 120 frames (WAV sounds)" PROPERTIES TIMEOUT 120 LABELS gpu
        FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
        ENVIRONMENT "MGE_MAX_FRAMES=120;PLATFORMER_SOUNDS=wav;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
endif()

# A replay (#537): recorded in real time, and played again as fast as it goes with the same state in every frame
if(MGE_BUILD_TESTS AND MGE_BUILD_CLI)
    set(replay_file "${CMAKE_BINARY_DIR}/tests/platformer2d.replay")
    add_test(NAME "replay: platformer2d recorded" COMMAND platformer2d WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    set_tests_properties("replay: platformer2d recorded" PROPERTIES TIMEOUT 120 LABELS gpu FIXTURES_SETUP platformer_replay
        FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
        ENVIRONMENT "MGE_MAX_FRAMES=90;MGE_RECORD=${replay_file};SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    add_test(NAME "replay: platformer2d played" COMMAND mge replay "${replay_file}" --binary $<TARGET_FILE:platformer2d>
             WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    set_tests_properties("replay: platformer2d played" PROPERTIES TIMEOUT 120 LABELS gpu FIXTURES_REQUIRED platformer_replay
        PASS_REGULAR_EXPRESSION "The same in every frame" FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
endif()

# Same game with its assets in one pack (#219): `mge pack` builds it, MGE_ASSET_PACK mounts it and MGE_ASSET_DIR
# points to an empty folder, so the levels and WAVs can only come from the pack ("ERROR" fails the test)
if(MGE_BUILD_TESTS AND MGE_BUILD_CLI)
    set(pack_dir "${CMAKE_BINARY_DIR}/tests/pack-smoke")
    add_test(NAME "smoke: platformer2d pack setup" COMMAND ${CMAKE_COMMAND} -E make_directory "${pack_dir}/empty")
    add_test(NAME "smoke: platformer2d mge pack" COMMAND mge pack "${PROJECT_SOURCE_DIR}/assets" -o "${pack_dir}/assets.pak")
    set_tests_properties("smoke: platformer2d pack setup" PROPERTIES FIXTURES_SETUP platformer_pack_dir)
    set_tests_properties("smoke: platformer2d mge pack" PROPERTIES
        FIXTURES_SETUP platformer_pack FIXTURES_REQUIRED platformer_pack_dir)
    add_test(NAME "smoke: platformer2d offscreen 60 frames (asset pack)" COMMAND platformer2d
             WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    set_tests_properties("smoke: platformer2d offscreen 60 frames (asset pack)" PROPERTIES TIMEOUT 120 LABELS gpu
        FIXTURES_REQUIRED platformer_pack
        FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
        ENVIRONMENT "MGE_MAX_FRAMES=60;PLATFORMER_SOUNDS=wav;MGE_ASSET_PACK=${pack_dir}/assets.pak;MGE_ASSET_DIR=${pack_dir}/empty;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
endif()
