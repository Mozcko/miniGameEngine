# Drive-in (#532): a video on a screen in the scene, or on all of the window, with sound and subtitles.
mge_add_game(drive_in
    SOURCES DriveInApp.cpp
    MODULES platform gpu graphics audio procgen ui video
    SMOKE_FRAMES 60)
