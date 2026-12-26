# Blizzard (#522): more than 100,000 particles on the GPU, that land on the scene. Zero assets.
mge_add_game(blizzard
    SOURCES BlizzardApp.cpp
    MODULES platform gpu graphics procgen
    SMOKE_FRAMES 30)
