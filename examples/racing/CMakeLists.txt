# Racing (#511): three laps against three cars on the engine's own vehicles. Zero assets.
# The track and the rules (Track, Race) are headless and tested in tests/examples/test_racing.cpp.
add_library(racing_logic STATIC Track.h Track.cpp Race.h Race.cpp)
target_link_libraries(racing_logic PUBLIC mge_core mge_physics mge_procgen)
target_include_directories(racing_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(racing_logic)

mge_add_game(racing
    SOURCES RacingApp.cpp
    LIBRARIES racing_logic
    SMOKE_FRAMES 120)
