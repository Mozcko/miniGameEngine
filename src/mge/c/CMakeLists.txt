add_library(mge_c STATIC
    App.cpp
    Audio.cpp
    CameraMotion.cpp
    Dialogue.cpp
    Ecs.cpp
    Errors.cpp
    Fx.cpp
    Models.cpp
    Input.cpp
    InputGlyph.cpp
    Items.cpp
    Quests.cpp
    Jolt.cpp
    Nav.cpp
    Net.cpp
    Physics.cpp
    Physics2D.cpp
    Abilities.cpp
    Acting.cpp
    Staging.cpp
    Attributes.cpp
    SoftBodies.cpp
    Terrain.cpp
    Strategy.cpp
    Vehicles.cpp
    Render.cpp
    Ui.cpp
    RenderSetup.cpp
    Views.cpp
    Water.cpp
    VolumetricFog.cpp
    Lighting2D.cpp
    Rigs.cpp
    CrashReports.cpp
    Services.cpp
    Replays.cpp
    Touch.cpp
    Accessibility.cpp
    Fonts.cpp
    Videos.cpp
    VoxelPhysics.cpp
    Worlds.cpp
    mge_c.h
    mge_c_internal.h
    mge_c_structs.h
)
add_library(mge::c ALIAS mge_c)
set_target_properties(mge_c PROPERTIES EXPORT_NAME c)
target_include_directories(mge_c PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(mge_c PUBLIC
    mge_core
    mge_procgen
    mge_voxel
    mge_synth
    mge_physics
    mge_gameplay
    mge_services
    mge_ui
    mge_net
)

if(UNIX AND NOT APPLE)
    target_link_libraries(mge_c PUBLIC m)
endif()

if(MGE_BUILD_MODULES)
    target_link_libraries(mge_c PUBLIC
        mge_platform
        mge_gpu
        mge_graphics
        mge_audio
    )
endif()

# Without it (-DMGE_VIDEO=OFF), mge_video_open fails
if(TARGET mge_video)
    target_link_libraries(mge_c PUBLIC mge_video)
endif()

mge_set_warnings(mge_c)

# Jolt (#382) is optional and not installed: the C API wraps it only in-tree builds with -DMGE_WITH_JOLT=ON,
# otherwise the mge_jolt_* functions report MGE_ERROR_UNSUPPORTED.
if(TARGET mge_jolt AND NOT MGE_INSTALL)
    set(MGE_C_HAS_JOLT 1)
else()
    set(MGE_C_HAS_JOLT 0)
endif()
target_compile_definitions(mge_c PRIVATE MGE_C_HAS_JOLT=${MGE_C_HAS_JOLT})
if(MGE_C_HAS_JOLT)
    target_link_libraries(mge_c PRIVATE mge_jolt)
endif()

if(MGE_BUILD_C_SHARED)
    add_library(mge_c_shared SHARED
        App.cpp
        Audio.cpp
    CameraMotion.cpp
        Dialogue.cpp
        Ecs.cpp
        Errors.cpp
        Fx.cpp
        Models.cpp
        Input.cpp
    InputGlyph.cpp
        Items.cpp
        Quests.cpp
        Jolt.cpp
        Nav.cpp
        Net.cpp
        Physics.cpp
        Physics2D.cpp
        Abilities.cpp
    Acting.cpp
    Staging.cpp
        Attributes.cpp
        SoftBodies.cpp
        Terrain.cpp
        Strategy.cpp
        Vehicles.cpp
        Render.cpp
        Ui.cpp
        RenderSetup.cpp
        Views.cpp
        Water.cpp
        VolumetricFog.cpp
        Lighting2D.cpp
        Rigs.cpp
    CrashReports.cpp
    Services.cpp
    Replays.cpp
    Touch.cpp
    Accessibility.cpp
    Fonts.cpp
    Videos.cpp
        VoxelPhysics.cpp
        Worlds.cpp
        mge_c.h
        mge_c_internal.h
        mge_c_structs.h
    )
    target_compile_definitions(mge_c_shared PRIVATE MGE_C_BUILD_SHARED=1 MGE_C_HAS_JOLT=${MGE_C_HAS_JOLT})
    if(MGE_C_HAS_JOLT)
        target_link_libraries(mge_c_shared PRIVATE mge_jolt)
    endif()
    target_include_directories(mge_c_shared PUBLIC
        $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:include>
    )
    target_link_libraries(mge_c_shared PUBLIC
        mge_core
        mge_procgen
        mge_voxel
        mge_synth
        mge_physics
        mge_gameplay
        mge_services
        mge_ui
        mge_net
    )
    if(MGE_BUILD_MODULES)
        target_link_libraries(mge_c_shared PUBLIC
            mge_platform
            mge_gpu
            mge_graphics
            mge_audio
        )
    endif()
    if(TARGET mge_video)
        target_link_libraries(mge_c_shared PUBLIC mge_video)
    endif()
    set_target_properties(mge_c_shared PROPERTIES
        OUTPUT_NAME mge_c
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
    mge_set_warnings(mge_c_shared)
endif()

mge_install_headers(c mge_c.h)
