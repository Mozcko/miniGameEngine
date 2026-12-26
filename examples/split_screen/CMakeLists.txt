# Split screen (#528): one to four players in one window, with a map, a mirror and a security camera. Zero assets.
mge_add_game(split_screen
    SOURCES SplitScreenApp.cpp
    MODULES platform gpu graphics procgen
    SMOKE_FRAMES 60)
