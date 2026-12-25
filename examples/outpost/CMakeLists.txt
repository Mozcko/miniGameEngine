# Outpost (#517): a small real-time strategy game, with fog of war, box selection and orders in formation.
# Zero assets.
add_library(outpost_logic STATIC Outpost.h Outpost.cpp)
target_link_libraries(outpost_logic PUBLIC mge_core mge_gameplay)
target_include_directories(outpost_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(outpost_logic)

mge_add_game(outpost
    SOURCES OutpostApp.cpp
    LIBRARIES outpost_logic
    MODULES platform gpu graphics audio ui gameplay
    SMOKE_FRAMES 120)
