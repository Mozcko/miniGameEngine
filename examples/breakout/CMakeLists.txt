# Zero-asset Breakout (#234): Renderer2D rects + built-in font, synthesized sounds, no files.
# The rules (BreakoutLogic) are headless and tested in tests/examples/test_breakout.cpp.
add_library(breakout_logic STATIC BreakoutLogic.h BreakoutLogic.cpp)
target_link_libraries(breakout_logic PUBLIC mge_core)
target_include_directories(breakout_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(breakout_logic)

mge_add_game(breakout
    SOURCES BreakoutApp.cpp
    LIBRARIES breakout_logic
    SMOKE_FRAMES 120)
