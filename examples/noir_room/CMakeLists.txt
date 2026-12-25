# Noir room (#417): zero-asset detective vertical slice for the narrative module (M15). A rainy office: framed
# camera cuts, a tungsten desk lamp hiding a contact bug, a leather notebook, a holoscreen whose broadcast masks
# the search, timed Yarn choices, close-up prop inspection, ShotDirector cutscenes and StorySave checkpoints.
add_library(noir_room_logic STATIC NoirRoomRules.h NoirRoomRules.cpp)
target_link_libraries(noir_room_logic PUBLIC mge_core mge_procgen mge_physics mge_narrative)
target_include_directories(noir_room_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(noir_room_logic)

# The view: procedural room, lights and shadows, rain, post grading from the director, dialogue UI, inspection
mge_add_game(noir_room
    SOURCES NoirRoomApp.cpp
    LIBRARIES noir_room_logic
    MODULES platform gpu graphics audio ui narrative
    SMOKE_FRAMES 120)
