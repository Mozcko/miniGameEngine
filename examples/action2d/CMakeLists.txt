# 2D action-platformer vertical slice (#226): five rooms, a dash that opens a gate, walkers, flyers, a mini-boss,
# save points; procedural sprites, particles, camera shake, hit-stop, map and pause menu. Zero assets.
add_library(action2d_logic STATIC Action2D.h Action2D.cpp)
target_link_libraries(action2d_logic PUBLIC mge_core mge_physics)
target_include_directories(action2d_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(action2d_logic)
