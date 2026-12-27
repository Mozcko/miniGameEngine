# The last train (#541, #551): a conversation at a station, with characters, scene and sounds of pure code. The
# cutscene and the dialogue are files, embedded; LAST_TRAIN_DATA=<this folder> reads them, with hot reload.
file(READ last_train.cutscene.json CUTSCENE_DATA)
file(READ last_train.yarn SCRIPT_DATA)
file(READ last_train.chapter.json CHAPTER_DATA)
file(READ last_train.stats.json STATS_DATA)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS last_train.cutscene.json last_train.yarn
    last_train.chapter.json last_train.stats.json)
configure_file(SceneData.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/SceneData.h @ONLY)

add_library(last_train_logic STATIC People.h People.cpp Station.h Station.cpp Story.h Story.cpp)
target_link_libraries(last_train_logic PUBLIC mge_core mge_procgen mge_gltf mge_narrative)
target_include_directories(last_train_logic PUBLIC ${PROJECT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/generated)
mge_set_warnings(last_train_logic)

mge_add_game(last_train
    SOURCES LastTrainApp.cpp
    LIBRARIES last_train_logic
    MODULES platform gpu graphics audio ui narrative
    SMOKE_FRAMES 120)
