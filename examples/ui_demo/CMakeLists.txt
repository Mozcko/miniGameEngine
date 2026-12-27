# UI toolkit demo (#207): HUD + pause menu, settings (volumes, name, key rebinding) and an inventory with drag & drop,
# usable with mouse, keyboard, gamepad or fingers (#536). Zero assets.
mge_add_game(ui_demo
    SOURCES UiDemoApp.cpp
    MODULES platform gpu graphics audio ui narrative
    SMOKE_FRAMES 120)

# One smoke test per screen (UI_DEMO_SCREEN); any ERROR fails
if(MGE_BUILD_TESTS)
    foreach(screen touch pause settings accessibility inventory capture quit qte)
        add_test(NAME "smoke: ui_demo offscreen 60 frames (${screen})" COMMAND ui_demo
                 WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        set_tests_properties("smoke: ui_demo offscreen 60 frames (${screen})" PROPERTIES
            TIMEOUT 120 LABELS gpu FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
            ENVIRONMENT "MGE_MAX_FRAMES=60;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;UI_DEMO_SCREEN=${screen};ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    endforeach()
endif()
