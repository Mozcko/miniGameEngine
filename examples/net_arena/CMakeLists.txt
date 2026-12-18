# net_arena (#376): lag-compensated hitscan over the network – a headless dedicated server and bot clients.
add_library(net_arena_logic STATIC Arena.h Arena.cpp)
target_link_libraries(net_arena_logic PUBLIC mge_core mge_net)
target_include_directories(net_arena_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(net_arena_logic)

# Smoke test: server + two bots for 20 simulated seconds at 100 ms latency; fails without a confirmed hit
mge_add_game(net_arena
    HEADLESS
    SOURCES ArenaApp.cpp
    LIBRARIES net_arena_logic
    SMOKE_FRAMES 1200)

# The playable view: first person in a window, against an in-process server and bot or a dedicated server
mge_add_game(net_arena_view
    SOURCES ArenaView.cpp
    LIBRARIES net_arena_logic
    MODULES platform gpu graphics
    SMOKE_FRAMES 120)
