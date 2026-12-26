# Engine modules. See docs/adr/0003-headless-core.md
#   mge_core      -> no SDL or GPU (always built): Application (runner + modules), Log, Time
#   mge_procgen   -> CPU procedural generation (headless): MeshData, primitives, noise, SDF
#   mge_voxel     -> voxel worlds (headless): blocks, chunks, VoxelWorld, meshing
#   mge_synth     -> procedural audio (headless): mixer, synthesis, effects, music
#   mge_physics   -> physics (headless): swept collisions, spatial queries
#   mge_ui        -> immediate-mode UI (headless): layout, widgets, focus navigation, draw list
#   mge_net       -> networking (headless): UDP / simulated transports, reliable connections, sessions
#   mge_gameplay  -> gameplay building blocks (headless): attributes, abilities, items
#   mge_narrative -> narrative toolkit (headless, opt-in, ADR 0014): room cameras, shots, hotspots, clues, chapter saves
#   mge_services  -> achievements, statistics, scores and cloud files (headless): local, and Steam with its SDK
#   mge_video     -> optional (MGE_VIDEO, on by default): MPEG-1 video files, with their sound (headless)
#   mge_jolt      -> optional (MGE_WITH_JOLT): full rigid-body dynamics and joints on Jolt Physics (headless)
#   mge_lua       -> optional (MGE_LUA): Lua 5.4 gameplay scripting with hot reload (headless)
#   mge_main      -> the engine's main() (calls the game's createApplication); core only
#   mge_platform  -> PlatformModule: window and input (SDL3)
#   mge_gpu       -> GpuModule + RAII wrappers over SDL3 GPU (Vulkan/Metal/D3D12), ADR 0001
#   mge_graphics  -> renderer over mge_gpu: Texture2D, MeshRenderer (embedded shaders)
#   mge_audio     -> AudioModule: the mge_synth mixer on the audio device (SDL3)

# Helper to install public headers preserving relative directory structure
function(mge_install_headers dest_subdir)
    if(NOT MGE_INSTALL)
        return()
    endif()
    foreach(hdr IN LISTS ARGN)
        get_filename_component(hdr_dir "${hdr}" DIRECTORY)
        if(hdr_dir)
            install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/${hdr}"
                    DESTINATION "include/mge/${dest_subdir}/${hdr_dir}")
        else()
            install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/${hdr}"
                    DESTINATION "include/mge/${dest_subdir}")
        endif()
    endforeach()
endfunction()

add_subdirectory(core)
add_subdirectory(app)
# Headless modules (no SDL or GPU): always built
add_subdirectory(procgen)
add_subdirectory(gltf)
add_subdirectory(voxel)
add_subdirectory(synth)
add_subdirectory(physics)
add_subdirectory(ui)
add_subdirectory(net)
add_subdirectory(gameplay)
add_subdirectory(narrative)
add_subdirectory(services)
if(MGE_VIDEO)
    add_subdirectory(video)
endif()
if(MGE_WITH_JOLT)
    add_subdirectory(jolt)
endif()
if(MGE_LUA)
    add_subdirectory(lua)
endif()

if(MGE_BUILD_MODULES)
    add_subdirectory(platform)
    add_subdirectory(gpu)
    add_subdirectory(graphics)
    add_subdirectory(audio)
    add_subdirectory(c)
endif()

# Installation and export of the mge package
if(MGE_INSTALL)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/mge.h" DESTINATION include/mge)
    install(FILES "${miniGameEngine_BINARY_DIR}/generated/include/mge/Version.h" DESTINATION include/mge)

    if(MGE_BUILD_MODULES)
        install(FILES
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/lighting.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/raymarch.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/sdf.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/sdf_pass.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/post.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/mesh_shading.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/sky.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/graphics/shaders/include/mge/cubemap.glsl"
            DESTINATION include/mge/shaders/include/mge
        )
    endif()

    set(MGE_EXPORT_TARGETS
        mge_core
        mge_main
        mge_procgen
        mge_gltf
        mge_voxel
        mge_synth
        mge_physics
        mge_ui
        mge_net
        mge_gameplay
        mge_narrative
        mge_services
    )
    if(MGE_VIDEO)
        list(APPEND MGE_EXPORT_TARGETS mge_video)
    endif()
    if(MGE_BUILD_MODULES)
        list(APPEND MGE_EXPORT_TARGETS
            mge_platform
            mge_gpu
            mge_graphics
            mge_audio
            mge_c
        )
    endif()

    install(TARGETS ${MGE_EXPORT_TARGETS}
        EXPORT mgeTargets
        ARCHIVE DESTINATION lib
        LIBRARY DESTINATION lib
        RUNTIME DESTINATION bin
        OBJECTS DESTINATION lib
        INCLUDES DESTINATION include
    )

    install(EXPORT mgeTargets
        NAMESPACE mge::
        DESTINATION lib/cmake/mge
    )
endif()
