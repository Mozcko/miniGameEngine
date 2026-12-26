# Paper stage (#534): characters cut out of paper that move with bones, meshes and IK.
mge_add_game(paper_stage
    SOURCES PaperStageApp.cpp
    MODULES platform gpu graphics audio procgen
    SMOKE_FRAMES 120)
