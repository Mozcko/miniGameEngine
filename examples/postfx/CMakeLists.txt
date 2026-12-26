# Post-processing demo (#215): a night courtyard with a bonfire, glowing crystals and spinning crates, shown
# with no post-processing, the "modern" preset (bloom, ACES, grading, vignette, FXAA), the "PS1" preset (low-res,
# 15-bit colour, dithering) and a custom CRT pass. Zero assets.
mge_add_game(postfx
    SOURCES PostFxApp.cpp
    MODULES platform gpu graphics
    SMOKE_FRAMES 120)
mge_add_shaders(postfx SHADERS shaders/crt.frag)

# One more smoke test per preset (POSTFX_PRESET=off|modern|ps1|crt|film)
if(MGE_BUILD_TESTS)
    foreach(preset ps1 crt film)
        add_test(NAME "smoke: postfx offscreen 60 frames (${preset})" COMMAND postfx
                 WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        set_tests_properties("smoke: postfx offscreen 60 frames (${preset})" PROPERTIES
            TIMEOUT 120 LABELS gpu FAIL_REGULAR_EXPRESSION "Validation Error"
            ENVIRONMENT "MGE_MAX_FRAMES=60;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;POSTFX_PRESET=${preset};ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    endforeach()
endif()
