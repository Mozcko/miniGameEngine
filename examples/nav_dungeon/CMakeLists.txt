# Navmesh demo (#209): enemies chase the player through a dungeon (procedural, or NAV_DUNGEON_MODEL=<file.glb>).
# The simulation (DungeonLogic) is headless and tested in tests/examples/test_nav_dungeon.cpp.
add_library(nav_dungeon_logic STATIC DungeonLogic.h DungeonLogic.cpp Guard.h Guard.cpp)
target_link_libraries(nav_dungeon_logic PUBLIC mge_core mge_procgen mge_gltf)
target_include_directories(nav_dungeon_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(nav_dungeon_logic)

mge_add_game(nav_dungeon
    SOURCES DungeonApp.cpp
    LIBRARIES nav_dungeon_logic
    MODULES platform gpu graphics gltf
    SMOKE_FRAMES 120)
