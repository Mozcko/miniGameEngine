# Particles demo (#213): bonfire + smoke, sword-hit sparks (3D billboards) and a 2D explosion. Zero assets.
mge_add_game(particles
    SOURCES ParticlesApp.cpp
    MODULES platform gpu graphics
    SMOKE_FRAMES 120)
