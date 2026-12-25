# Golden drop (#510): a physics puzzle with 2D bodies that rotate, ropes and a seesaw. Zero assets.
# The rules (GoldenDrop) are headless and tested in tests/examples/test_golden_drop.cpp.
add_library(golden_drop_logic STATIC GoldenDrop.h GoldenDrop.cpp)
target_link_libraries(golden_drop_logic PUBLIC mge_core mge_physics)
target_include_directories(golden_drop_logic PUBLIC ${PROJECT_SOURCE_DIR})
mge_set_warnings(golden_drop_logic)

mge_add_game(golden_drop
    SOURCES GoldenDropApp.cpp
    LIBRARIES golden_drop_logic
    SMOKE_FRAMES 120)
