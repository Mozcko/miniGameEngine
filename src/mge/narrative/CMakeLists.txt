# Narrative toolkit (#405, ADR 0014), headless: framed room cameras, shot direction, hotspots, clue journals,
# stealth and chapter saves for 3D narrative games. Opt-in; no SDL or GPU.
add_library(mge_narrative STATIC
    Narrative.h Narrative.cpp
    Hotspot.h Hotspot.cpp
    PropInspect.h PropInspect.cpp
    QuickTime.h QuickTime.cpp
    QteUi.h
    ChoiceLog.h ChoiceLog.cpp
    ChoiceUi.h
    ShotCamera.h ShotCamera.cpp
    ShotDirector.h ShotDirector.cpp
    ShotLook.h
    CameraZone.h CameraZone.cpp
    MovementLatch.h MovementLatch.cpp
    ClueJournal.h ClueJournal.cpp
    AcousticStealth.h AcousticStealth.cpp
    ActionPrompt.h ActionPrompt.cpp
    Cutscene.h Cutscene.cpp
    CutscenePlayer.h CutscenePlayer.cpp
    DialogueCamera.h DialogueCamera.cpp
    DialogueStage.h DialogueStage.cpp
    NarrativeReader.h
    ChapterManifest.h ChapterManifest.cpp
    StorySave.h StorySave.cpp
    NarrativeTrace.h NarrativeTrace.cpp
    SceneConvention.h SceneConvention.cpp
    DevShotDumper.h DevShotDumper.cpp
)
add_library(mge::narrative ALIAS mge_narrative)
set_target_properties(mge_narrative PROPERTIES EXPORT_NAME narrative)
target_include_directories(mge_narrative PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_narrative PUBLIC mge_core mge_physics mge_gltf)
mge_set_warnings(mge_narrative)

# For <mge/mge.h>: targets linking this module see MGE_HAS_NARRATIVE
target_compile_definitions(mge_narrative INTERFACE MGE_HAS_NARRATIVE=1)

mge_install_headers(narrative
    Narrative.h
    Hotspot.h
    PropInspect.h
    ShotCamera.h
    ShotDirector.h
    ShotLook.h
    CameraZone.h
    MovementLatch.h
    ClueJournal.h
    AcousticStealth.h
    ActionPrompt.h
    QuickTime.h
    QteUi.h
    ChoiceLog.h
    ChoiceUi.h
    Cutscene.h
    CutscenePlayer.h
    DialogueCamera.h
    DialogueStage.h
    ChapterManifest.h
    StorySave.h
    NarrativeTrace.h
    SceneConvention.h
    DevShotDumper.h
)
