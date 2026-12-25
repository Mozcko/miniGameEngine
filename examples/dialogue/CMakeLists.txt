# Dialogue demo (#221): a branching conversation in English and Spanish (Yarn-style script, string table,
# typewriter dialogue box), with a quest (#516). Zero assets.
mge_add_game(dialogue
    SOURCES DialogueApp.cpp
    MODULES platform gpu graphics gameplay ui
    SMOKE_FRAMES 120)

if(MGE_BUILD_TESTS)
    add_test(NAME "smoke: dialogue offscreen 60 frames (Spanish)" COMMAND dialogue
             WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    set_tests_properties("smoke: dialogue offscreen 60 frames (Spanish)" PROPERTIES
        TIMEOUT 120 LABELS gpu FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
        ENVIRONMENT "MGE_MAX_FRAMES=60;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;DIALOGUE_LANG=es;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    add_test(NAME "smoke: dialogue plays its quest" COMMAND dialogue WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
    set_tests_properties("smoke: dialogue plays its quest" PROPERTIES
        TIMEOUT 120 LABELS gpu FAIL_REGULAR_EXPRESSION "Validation Error|ERROR"
        ENVIRONMENT "MGE_MAX_FRAMES=1000;MGE_DETERMINISTIC=1;SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;DIALOGUE_DEMO=22;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
endif()
