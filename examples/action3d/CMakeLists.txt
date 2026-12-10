# 3D third-person action vertical slice (#225): a dungeon room, stamina combat, dodge rolls with i-frames, two
# skeletons with navmesh AI, a bonfire checkpoint and the corpse run. Procedural content (no asset packs).
add_library(action3d_logic STATIC Action3D.h Action3D.cpp)
target_link_libraries(action3d_logic PUBLIC mge_core mge_procgen mge_physics)
target_include_directories(action3d_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(action3d_logic)

# The playable view: procedural skinned characters, third-person camera, shadows, particles, HUD and menus
add_library(action3d_humanoid STATIC Humanoid.h Humanoid.cpp)
target_link_libraries(action3d_humanoid PUBLIC mge_gltf mge_procgen)
target_include_directories(action3d_humanoid PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(action3d_humanoid)

mge_add_game(action3d
    SOURCES Action3DApp.cpp
    LIBRARIES action3d_logic action3d_humanoid
    MODULES platform gpu graphics audio gltf ui
    SMOKE_FRAMES 120)
