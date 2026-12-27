# --- doctest (development only, never linked into the game) ---
include(FetchContent)
FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
    URL_HASH SHA256=632ed2c05a7f53fa961381497bf8069093f0d6628c5f26286161fbd32a560186
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    # We only need the header and scripts/cmake/doctest.cmake: SOURCE_SUBDIR points to a
    # folder without CMakeLists so doctest's CMakeLists is not executed (it requests CMake 3.0,
    # which CMake 4 no longer accepts).
    SOURCE_SUBDIR do-not-configure
)
FetchContent_MakeAvailable(doctest)

add_library(doctest_header INTERFACE)
target_include_directories(doctest_header SYSTEM INTERFACE ${doctest_SOURCE_DIR})
if(EMSCRIPTEN)
    mge_wasm_node_files(doctest_header)
endif()

include(${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake)

# --- Core tests: link only mge_core (no SDL or GPU) ---
add_executable(mge_core_tests
    test_main.cpp
    core/test_application.cpp
    core/test_replay.cpp
    core/test_frame_limiter.cpp
    core/test_system.cpp
    core/test_allocations.cpp
    core/test_inspect.cpp
    core/test_assets.cpp
    core/test_camera.cpp
    core/test_camera2d.cpp
    core/test_view.cpp
    core/test_json.cpp
    core/test_sprite_sheet.cpp
    core/test_tilemap.cpp
    core/test_lighting2d.cpp
    core/test_rig2d.cpp
    core/test_dragon_bones.cpp
    core/test_animation.cpp
    core/test_spring_bones.cpp
    core/test_animator.cpp
    core/test_ik.cpp
    core/test_easing.cpp
    core/test_ecs.cpp
    core/test_ecs_groups.cpp
    core/test_geometry.cpp
    core/test_grid_hierarchy.cpp
    core/test_grid_path.cpp
    core/test_grid_search.cpp
    core/test_flow_field.cpp
    core/test_hex_nav.cpp
    core/test_nav_mesh.cpp
    core/test_nav_volume.cpp
    core/test_shadow_cascades.cpp
    core/test_particles.cpp
    core/test_local_lights.cpp
    core/test_light_grid.cpp
    core/test_decals.cpp
    core/test_water.cpp
    core/test_lod_occlusion.cpp
    core/test_morph.cpp
    core/test_face.cpp
    core/test_gestures.cpp
    core/test_attention.cpp core/test_staging.cpp
    core/test_lip_sync.cpp
    core/test_overlay.cpp
    core/test_localization.cpp
    core/test_dialogue.cpp
    core/test_world.cpp
    core/test_serialization.cpp
    core/test_hot_reload.cpp
    core/test_asset_manager.cpp
    core/test_asset_pack.cpp
    core/test_ai.cpp
    core/test_input.cpp
    core/test_input_glyph.cpp
    core/test_color_vision.cpp
    core/test_touch.cpp
    core/test_input_math.cpp
    core/test_jobs.cpp
    core/test_task_graph.cpp
    core/test_parallel_systems.cpp
    core/test_parallel_loops.cpp
    core/test_log.cpp
    core/test_random.cpp
    core/test_smoothing.cpp
    core/test_spsc_queue.cpp
    core/test_log_stripped.cpp
    core/test_profiler.cpp
    core/test_camera_motion.cpp
    core/test_chase_camera.cpp
    core/test_third_person_camera.cpp
    core/test_time.cpp
    core/test_timer.cpp
    core/test_tween.cpp
    core/test_sequence.cpp
    core/test_event_bus.cpp
    core/test_umbrella.cpp
    core/test_version.cpp
)
target_link_libraries(mge_core_tests PRIVATE mge_core doctest_header)
mge_set_warnings(mge_core_tests)
if(NOT EMSCRIPTEN) # No signals, and no other programs
    add_executable(mge_crash_child core/crash_child.cpp) # Dies on purpose (#539)
    target_link_libraries(mge_crash_child PRIVATE mge_core)
    mge_set_warnings(mge_crash_child)
    if(MGE_SANITIZERS AND NOT MSVC)
        target_compile_options(mge_crash_child PRIVATE -fno-sanitize=undefined) # Would end it before the signal
    endif()
    # A program of their own, that the CI's Windows job builds too
    add_executable(mge_crash_tests test_main.cpp core/test_crash_report.cpp)
    target_link_libraries(mge_crash_tests PRIVATE mge_core doctest_header)
    mge_set_warnings(mge_crash_tests)
    add_dependencies(mge_crash_tests mge_crash_child)
    target_compile_definitions(mge_crash_tests PRIVATE MGE_CRASH_CHILD="$<TARGET_FILE:mge_crash_child>")
    doctest_discover_tests(mge_crash_tests TEST_PREFIX "crash: ")
endif()
doctest_discover_tests(mge_core_tests TEST_PREFIX "core: ")

# --- Headless module tests (no SDL or GPU): always built ---
add_executable(mge_procgen_tests
    test_main.cpp
    procgen/test_brdf.cpp
    procgen/test_font.cpp
    procgen/test_image.cpp
    procgen/test_image_diff.cpp
    procgen/test_png.cpp
    procgen/test_ktx2.cpp
    procgen/test_meshdata.cpp
    procgen/test_primitives.cpp
    procgen/test_mesh_ops.cpp
    procgen/test_noise.cpp
    procgen/test_heightfield.cpp procgen/test_terrain_lod.cpp
    procgen/test_sdf.cpp
)
target_link_libraries(mge_procgen_tests PRIVATE mge_procgen doctest_header)
mge_set_warnings(mge_procgen_tests)
doctest_discover_tests(mge_procgen_tests TEST_PREFIX "procgen: ")

add_executable(mge_gltf_tests
    test_main.cpp
    gltf/test_gltf.cpp
)
target_link_libraries(mge_gltf_tests PRIVATE mge_gltf doctest_header)
mge_set_warnings(mge_gltf_tests)
doctest_discover_tests(mge_gltf_tests TEST_PREFIX "gltf: ")

add_executable(mge_synth_tests
    test_main.cpp
    synth/test_mixer.cpp
    synth/test_synth.cpp
    synth/test_offline.cpp
    synth/test_reverb.cpp
    synth/test_sfx.cpp
    synth/test_music.cpp
    synth/test_spatial.cpp
    synth/test_buses.cpp
    synth/test_stream.cpp
    synth/test_speech.cpp
    synth/test_no_alloc.cpp
)
target_link_libraries(mge_synth_tests PRIVATE mge_synth doctest_header)
mge_set_warnings(mge_synth_tests)
doctest_discover_tests(mge_synth_tests TEST_PREFIX "synth: ")

add_executable(mge_voxel_tests
    test_main.cpp
    voxel/test_bit_mesher.cpp
    voxel/test_block_registry.cpp
    voxel/test_block_edits.cpp
    voxel/test_chunk_coords.cpp
    voxel/test_chunk_lod.cpp
    voxel/test_chunk_mesher.cpp
    voxel/test_parallel.cpp
    voxel/test_streaming.cpp
    voxel/test_voxel_raycast.cpp
    voxel/test_voxel_world.cpp
)
target_link_libraries(mge_voxel_tests PRIVATE mge_voxel doctest_header)
mge_set_warnings(mge_voxel_tests)
doctest_discover_tests(mge_voxel_tests TEST_PREFIX "voxel: ")

add_executable(mge_physics_tests
    test_main.cpp
    physics/test_collision.cpp
    physics/test_character.cpp
    physics/test_root_motion.cpp
    physics/test_mesh_collider.cpp
    physics/test_terrain_collision.cpp
    physics/test_voxel_nav.cpp
    physics/test_collision_world.cpp
    physics/test_capsule_character.cpp
    physics/test_capsule_fuzz.cpp
    physics/test_spatial_hash.cpp
    physics/test_rigid_body.cpp
    physics/test_rigid_body_rotation.cpp
    physics/test_sleeping_bodies.cpp
    physics/test_joints.cpp
    physics/test_vehicle.cpp
    physics/test_tile_collision2d.cpp
    physics/test_kinematic2d.cpp
    physics/test_collision2d.cpp
    physics/test_rigid_body2d.cpp
    physics/test_soft_body.cpp
    physics/test_steady_state.cpp
)
target_link_libraries(mge_physics_tests PRIVATE mge_physics doctest_header)
mge_set_warnings(mge_physics_tests)
doctest_discover_tests(mge_physics_tests TEST_PREFIX "physics: ")

# Video (#532): on unless -DMGE_VIDEO=OFF
if(MGE_VIDEO)
    add_executable(mge_video_tests test_main.cpp video/test_video.cpp)
    target_link_libraries(mge_video_tests PRIVATE mge_video doctest_header)
    target_compile_definitions(mge_video_tests PRIVATE
        MGE_VIDEO_CLIP="${CMAKE_CURRENT_SOURCE_DIR}/video/clips/sync.mpg")
    mge_set_warnings(mge_video_tests)
    doctest_discover_tests(mge_video_tests TEST_PREFIX "video: ")
endif()

# Optional Jolt module (#222): -DMGE_WITH_JOLT=ON
if(MGE_WITH_JOLT)
    add_executable(mge_jolt_tests test_main.cpp jolt/test_jolt.cpp)
    target_link_libraries(mge_jolt_tests PRIVATE mge_jolt doctest_header)
    mge_set_warnings(mge_jolt_tests)
    doctest_discover_tests(mge_jolt_tests TEST_PREFIX "jolt: ")
    if(MGE_BUILD_EXAMPLES)
        add_executable(catapult_tests test_main.cpp examples/test_catapult.cpp)
        target_link_libraries(catapult_tests PRIVATE catapult_logic doctest_header)
        mge_set_warnings(catapult_tests)
        doctest_discover_tests(catapult_tests TEST_PREFIX "catapult: ")
    endif()
endif()

# --- Module tests (require SDL; do not open a window) ---
if(MGE_BUILD_MODULES)
    add_executable(mge_platform_tests
        test_main.cpp
        platform/test_sdl_input.cpp
        platform/test_paths.cpp
        platform/test_umbrella_platform.cpp
    )
    target_link_libraries(mge_platform_tests PRIVATE mge_platform doctest_header)
    mge_set_warnings(mge_platform_tests)
    doctest_discover_tests(mge_platform_tests TEST_PREFIX "platform: ")

    # Audio with SDL's dummy driver (no sound card)
    add_executable(mge_audio_tests test_main.cpp audio/test_audio_module.cpp audio/test_ogg.cpp)
    target_link_libraries(mge_audio_tests PRIVATE mge_audio doctest_header)
    mge_set_warnings(mge_audio_tests)
    doctest_discover_tests(mge_audio_tests TEST_PREFIX "audio: "
        PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")

    # GPU (SDL3 GPU, Vulkan). Headless: renders to textures. Skipped without a GPU (MGE_REQUIRE_GPU=1 → fails).
    # With sanitizers, LeakSanitizer is disabled: Mesa drivers leak memory that LSan cannot attribute.
    add_executable(mge_gpu_tests
        test_main.cpp
        gpu/test_gpu_color_vision.cpp
        gpu/test_gpu_compute.cpp
        gpu/test_gpu_device.cpp
        gpu/test_gpu_hot_reload.cpp
        gpu/test_gpu_noise.cpp
        gpu/test_gpu_shaders.cpp
        gpu/test_gpu_swapchain.cpp
        gpu/test_gpu_timer.cpp
    )
    target_link_libraries(mge_gpu_tests PRIVATE mge_gpu doctest_header)
    mge_add_shaders(mge_gpu_tests SHADERS
        gpu/shaders/test_triangle.vert
        gpu/shaders/test_triangle.frag
        gpu/shaders/test_square.comp
        gpu/shaders/test_multiply.comp
        gpu/shaders/test_sdf_raymarch.comp)

    # Vulkan validation errors appear in test output: CTest fails any GPU test that prints them
    # (FAIL_REGULAR_EXPRESSION). The probe triggers one intentionally and passes only if it is seen.
    add_executable(gpu_validation_probe gpu/ValidationProbe.cpp)
    target_link_libraries(gpu_validation_probe PRIVATE mge_gpu)
    mge_set_warnings(gpu_validation_probe)
    mge_add_shaders(gpu_validation_probe SHADERS gpu/shaders/test_triangle.vert gpu/shaders/test_triangle.frag)
    add_test(NAME "gpu: validation fails on incorrect API usage" COMMAND gpu_validation_probe)
    set_tests_properties("gpu: validation fails on incorrect API usage" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0:abort_on_error=1"
        PASS_REGULAR_EXPRESSION "VUID-VkGraphicsPipelineCreateInfo-layout-07988")

    # Engine frame capture (#357): MGE_CAPTURE on the SDF demo, twice, bit-identical. Not "gpu:" so the macOS job
    # (which runs "^gpu:" tests without SDL_VIDEODRIVER=offscreen) skips it, like the smoke tests
    if(TARGET sdf_scene)
        add_test(NAME "capture: MGE_CAPTURE writes PNG + JSON, identical across runs and with GPU times"
                 COMMAND ${CMAKE_COMMAND} -DGAME=$<TARGET_FILE:sdf_scene> -DOUT=${CMAKE_CURRENT_BINARY_DIR}/capture
                         -DFRAMES=30,60 -P ${CMAKE_CURRENT_SOURCE_DIR}/scripts/CheckCapture.cmake
                 WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/smoke-cwd)
        set_tests_properties("capture: MGE_CAPTURE writes PNG + JSON, identical across runs and with GPU times" PROPERTIES
            LABELS gpu TIMEOUT 180
            ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
        # GPU times (#530): the passes of the engine are in the profiler
        if(TARGET mge)
            add_test(NAME "cli: mge inspect --gpu sdf_scene"
                     COMMAND mge inspect --gpu --binary $<TARGET_FILE:sdf_scene> --frame 5
                             --out ${CMAKE_CURRENT_BINARY_DIR}/inspect-gpu.json
                     WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/smoke-cwd)
            set_tests_properties("cli: mge inspect --gpu sdf_scene" PROPERTIES
                LABELS gpu TIMEOUT 120 PASS_REGULAR_EXPRESSION "gpu\\.frame.*gpu\\.scene.*\"timing\":true"
                FAIL_REGULAR_EXPRESSION "Validation Error"
                ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
        endif()
    endif()

    # Visual snapshots (#358): `mge snapshot` per example with a snapshots.json (goldens in examples/<x>/snapshots/;
    # diffs in <build>/snapshots/<x>/). MGE_UPDATE_GOLDEN=1 rewrites the goldens
    foreach(example sdf_scene action2d action3d catapult noir_room outpost spell_arena split_screen blizzard target_range highlands lagoon_hall misty_chapel ui_demo dialogue
            postfx drive_in paper_stage last_train)
        if(TARGET mge AND TARGET ${example} AND EXISTS ${PROJECT_SOURCE_DIR}/examples/${example}/snapshots.json)
            add_test(NAME "snapshot: ${example}"
                     COMMAND $<TARGET_FILE:mge> snapshot --binary $<TARGET_FILE:${example}>
                             --spec ${PROJECT_SOURCE_DIR}/examples/${example}/snapshots.json
                             --out ${CMAKE_BINARY_DIR}/snapshots/${example}
                     WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/smoke-cwd)
            set_tests_properties("snapshot: ${example}" PROPERTIES
                LABELS "gpu;snapshot" TIMEOUT 300
                ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
        endif()
    endforeach()

    # Render: scenes compared against reference images (tests/render/golden). MGE_UPDATE_GOLDEN=1 rewrites them
    add_executable(render_tests
        test_main.cpp
        render/RenderTest.h render/RenderTest.cpp
        render/test_render_scenes.cpp
        render/test_graphics.cpp
        render/test_text.cpp
        render/test_tilemap_draw.cpp
        render/test_lighting2d_draw.cpp
        render/test_rig_draw.cpp
        render/test_daynight.cpp
        render/test_skinning.cpp
        render/test_parallel_models.cpp
        render/test_particles2d.cpp
        render/test_local_lights.cpp
        render/test_light_clusters.cpp
        render/test_decals.cpp
        render/test_reflections.cpp
        render/test_volumetric_fog.cpp
        render/test_terrain.cpp
        render/test_gpu_scene.cpp
        render/test_gpu_particles.cpp
        render/test_temporal.cpp
        render/test_occlusion.cpp
        render/test_morph.cpp
        render/test_pbr.cpp
        render/test_environment.cpp
        render/test_ssao.cpp
        render/test_inspect.cpp
        render/test_texture_sampling.cpp
        render/test_dof.cpp
        render/test_instancing.cpp
        render/test_particles3d.cpp
        render/test_shadows.cpp
        render/test_ui_widgets.cpp
        render/test_views.cpp
        render/test_asset_loaders.cpp
        render/test_postfx.cpp
        render/test_ktx2.cpp
        render/test_dynamic_mesh.cpp
    )
    target_link_libraries(render_tests PRIVATE mge_graphics sandbox_world platformer2d_view doctest_header)
    if(TARGET mge_video)
        target_sources(render_tests PRIVATE render/test_video_texture.cpp)
        target_link_libraries(render_tests PRIVATE mge_video)
        target_compile_definitions(render_tests PRIVATE MGE_VIDEO_CLIP="${CMAKE_CURRENT_SOURCE_DIR}/video/clips/sync.mpg")
    endif()
    if(MGE_BUILD_CLI) # KTX2 render tests encode with the CLI's mge texture compress (#385)
        target_link_libraries(render_tests PRIVATE mge_cli_core)
        target_compile_definitions(render_tests PRIVATE MGE_TEST_HAS_TEXTURE_TOOLS=1)
    endif()
    target_compile_definitions(render_tests PRIVATE
        MGE_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets"
        MGE_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/render/golden"
        MGE_RENDER_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/render_output")
    mge_set_warnings(render_tests)
    mge_add_shaders(render_tests SHADERS
        render/shaders/vertex_colors.vert render/shaders/vertex_colors.frag
        render/shaders/lit_mesh.vert render/shaders/lit_mesh.frag
        render/shaders/sdf_clipped_sphere.frag
        render/shaders/post_invert.frag render/shaders/post_depth_tint.frag)
    doctest_discover_tests(render_tests TEST_PREFIX "render: "
        PROPERTIES LABELS gpu ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0:abort_on_error=1"
                   FAIL_REGULAR_EXPRESSION "Validation Error")
    mge_set_warnings(mge_gpu_tests)
    doctest_discover_tests(mge_gpu_tests TEST_PREFIX "gpu: "
        PROPERTIES LABELS gpu ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0:abort_on_error=1"
                   FAIL_REGULAR_EXPRESSION "Validation Error")
endif()

# Optional Lua scripting (#188): -DMGE_LUA=ON
if(MGE_LUA)
    add_executable(mge_lua_tests test_main.cpp lua/test_lua.cpp)
    target_link_libraries(mge_lua_tests PRIVATE mge_lua doctest_header)
    mge_set_warnings(mge_lua_tests)
    doctest_discover_tests(mge_lua_tests TEST_PREFIX "lua: ")
endif()

add_executable(mge_net_tests test_main.cpp net/test_net.cpp net/test_bitstream.cpp)
target_link_libraries(mge_net_tests PRIVATE mge_net doctest_header)
mge_set_warnings(mge_net_tests)
doctest_discover_tests(mge_net_tests TEST_PREFIX "net: ")

# Gameplay building blocks (#513): headless, also built by the core-only job
add_executable(mge_services_tests test_main.cpp
    services/test_local_services.cpp
)
target_link_libraries(mge_services_tests PRIVATE mge_services doctest_header)
mge_set_warnings(mge_services_tests)
doctest_discover_tests(mge_services_tests TEST_PREFIX "services: ")
# The code for Steam, against a small imitation of its SDK, which isn't part of the engine (#538)
add_executable(mge_steam_tests test_main.cpp
    services/fake_steam/FakeSteam.cpp
    services/fake_steam/steam/steam_api.h
    services/test_steam_services.cpp
    ${miniGameEngine_SOURCE_DIR}/src/mge/services/LocalServices.cpp
    ${miniGameEngine_SOURCE_DIR}/src/mge/services/PlatformServices.cpp
    ${miniGameEngine_SOURCE_DIR}/src/mge/services/SteamServices.cpp
)
# SYSTEM, like the real one: its names are not ours
target_include_directories(mge_steam_tests SYSTEM PRIVATE services/fake_steam)
target_link_libraries(mge_steam_tests PRIVATE mge_core doctest_header)
mge_set_warnings(mge_steam_tests)
doctest_discover_tests(mge_steam_tests TEST_PREFIX "services: ")

add_executable(mge_gameplay_tests test_main.cpp
    gameplay/test_abilities.cpp
    gameplay/test_attributes.cpp
    gameplay/test_inventory.cpp
    gameplay/test_quests.cpp
    gameplay/test_strategy.cpp
)
target_link_libraries(mge_gameplay_tests PRIVATE mge_gameplay mge_ui doctest_header)
mge_set_warnings(mge_gameplay_tests)
doctest_discover_tests(mge_gameplay_tests TEST_PREFIX "gameplay: ")

# Narrative toolkit (#406, ADR 0014): headless, also built by the core-only job
add_executable(mge_narrative_tests test_main.cpp
    narrative/test_narrative.cpp
    narrative/test_hotspots.cpp
    narrative/test_shot_director.cpp
    narrative/test_dialogue_stage.cpp
    narrative/test_staging.cpp
    narrative/test_cameras.cpp
    narrative/test_cutscenes.cpp
    narrative/test_quick_time.cpp
    narrative/test_camera_zones.cpp
    narrative/test_chapter_continuity.cpp
    narrative/test_choices.cpp
    narrative/test_gameplay_systems.cpp
    narrative/test_scene_convention.cpp
)
target_link_libraries(mge_narrative_tests PRIVATE mge_narrative mge_ui doctest_header)
mge_set_warnings(mge_narrative_tests)
doctest_discover_tests(mge_narrative_tests TEST_PREFIX "narrative: ")

# UI (#207): headless layout, widgets and focus navigation
add_executable(mge_ui_tests test_main.cpp ui/test_ui.cpp ui/test_touch_controls.cpp ui/test_touch_gamepad.cpp ui/test_subtitles.cpp
    ui/test_glyphs.cpp)
target_link_libraries(mge_ui_tests PRIVATE mge_ui doctest_header)
mge_set_warnings(mge_ui_tests)
doctest_discover_tests(mge_ui_tests TEST_PREFIX "ui: ")

# --- Sandbox tests (require engine modules) ---
if(MGE_BUILD_MODULES)
    add_executable(game_tests
        test_main.cpp
        game/test_sandbox_blocks.cpp
        game/test_sandbox_terrain.cpp
        game/test_sandbox_audio.cpp
        game/test_sandbox_save.cpp
    )
    target_link_libraries(game_tests PRIVATE sandbox_world doctest_header)
    mge_set_warnings(game_tests)
    doctest_discover_tests(game_tests TEST_PREFIX "game: ")

    # 2D Platformer (#45): ASCII levels and physics, headless
    add_executable(platformer_tests test_main.cpp examples/test_platformer.cpp)
    target_link_libraries(platformer_tests PRIVATE platformer2d_logic doctest_header)
    mge_set_warnings(platformer_tests)
    doctest_discover_tests(platformer_tests TEST_PREFIX "platformer: ")

    # 3D action vertical slice (#225): combat rules, AI, bonfire, corpse run – headless
    add_executable(action3d_tests test_main.cpp examples/test_action3d.cpp)
    target_link_libraries(action3d_tests PRIVATE action3d_logic action3d_humanoid doctest_header)
    mge_set_warnings(action3d_tests)
    doctest_discover_tests(action3d_tests TEST_PREFIX "action3d: ")
    # Noir room vertical slice (#417): the narrative puzzle, timed choices and checkpoints – headless
    add_executable(noir_room_tests test_main.cpp examples/test_noir_room.cpp)
    target_link_libraries(noir_room_tests PRIVATE noir_room_logic doctest_header)
    mge_set_warnings(noir_room_tests)
    doctest_discover_tests(noir_room_tests TEST_PREFIX "noir_room: ")

    add_executable(last_train_tests test_main.cpp examples/test_last_train.cpp)
    target_link_libraries(last_train_tests PRIVATE last_train_logic doctest_header)
    mge_set_warnings(last_train_tests)
    doctest_discover_tests(last_train_tests TEST_PREFIX "last_train: ")
    # 2D action vertical slice (#226): rooms, abilities, combat, saves – headless
    add_executable(action2d_tests test_main.cpp examples/test_action2d.cpp)
    target_link_libraries(action2d_tests PRIVATE action2d_logic doctest_header)
    mge_set_warnings(action2d_tests)
    doctest_discover_tests(action2d_tests TEST_PREFIX "action2d: ")

    # SDF Glide demo (#66): SDF canyon, collisions, motes, logic and synth audio, headless
    add_executable(sdf_glide_tests test_main.cpp examples/test_sdf_glide.cpp)
    target_link_libraries(sdf_glide_tests PRIVATE sdf_glide_logic mge_procgen doctest_header)
    mge_set_warnings(sdf_glide_tests)
    doctest_discover_tests(sdf_glide_tests TEST_PREFIX "sdf_glide: ")

    # Breakout (#234): paddle, bounces, bricks, lives and score, headless
    add_executable(breakout_tests test_main.cpp examples/test_breakout.cpp)
    target_link_libraries(breakout_tests PRIVATE breakout_logic doctest_header)
    mge_set_warnings(breakout_tests)
    doctest_discover_tests(breakout_tests TEST_PREFIX "breakout: ")

    # Golden drop (#510): the levels of the physics puzzle, headless
    add_executable(golden_drop_tests test_main.cpp examples/test_golden_drop.cpp)
    target_link_libraries(golden_drop_tests PRIVATE golden_drop_logic doctest_header)
    mge_set_warnings(golden_drop_tests)
    doctest_discover_tests(golden_drop_tests TEST_PREFIX "golden_drop: ")

    # Outpost (#517): the rules of the strategy game, headless
    add_executable(outpost_tests test_main.cpp examples/test_outpost.cpp)
    target_link_libraries(outpost_tests PRIVATE outpost_logic doctest_header)
    mge_set_warnings(outpost_tests)
    doctest_discover_tests(outpost_tests TEST_PREFIX "outpost: ")

    # Spell arena (#514, #515): spells and items from JSON, headless
    add_executable(spell_arena_tests test_main.cpp examples/test_spell_arena.cpp)
    target_link_libraries(spell_arena_tests PRIVATE spell_arena_logic doctest_header)
    mge_set_warnings(spell_arena_tests)
    doctest_discover_tests(spell_arena_tests TEST_PREFIX "spell_arena: ")
    if(TARGET mge)
        add_test(NAME "validate: spells.abilities.json"
                 COMMAND mge validate ${PROJECT_SOURCE_DIR}/examples/spell_arena/spells.abilities.json)
        add_test(NAME "validate: arena.items.json"
                 COMMAND mge validate ${PROJECT_SOURCE_DIR}/examples/spell_arena/arena.items.json)
    endif()

    # Racing (#511): the track, the drivers and the laps, headless
    add_executable(racing_tests test_main.cpp examples/test_racing.cpp)
    target_link_libraries(racing_tests PRIVATE racing_logic doctest_header)
    mge_set_warnings(racing_tests)
    doctest_discover_tests(racing_tests TEST_PREFIX "racing: ")

    # Navmesh dungeon (#209): enemies chase the player on a navmesh built from the level mesh, headless
    add_executable(nav_dungeon_tests test_main.cpp examples/test_nav_dungeon.cpp)
    target_link_libraries(nav_dungeon_tests PRIVATE nav_dungeon_logic doctest_header)
    mge_set_warnings(nav_dungeon_tests)
    doctest_discover_tests(nav_dungeon_tests TEST_PREFIX "nav_dungeon: ")

    # net_arena (#376): lag-compensated hitscan between bots over a simulated 100 ms link, headless
    add_executable(net_arena_tests test_main.cpp examples/test_net_arena.cpp)
    target_link_libraries(net_arena_tests PRIVATE net_arena_logic doctest_header)
    mge_set_warnings(net_arena_tests)
    doctest_discover_tests(net_arena_tests TEST_PREFIX "net_arena: ")
endif()

# --- mge CLI tests ---
if(MGE_BUILD_CLI)
    add_executable(mge_cli_tests
        test_main.cpp
        cli/test_cli.cpp cli/test_android.cpp
        cli/test_wizard.cpp
        cli/test_validate.cpp
        cli/test_snapshot.cpp
        cli/test_texture.cpp
        cli/test_font.cpp
        cli/test_lipsync.cpp
        cli/test_mesh.cpp
    )
    target_link_libraries(mge_cli_tests PRIVATE mge_cli_core mge_gltf doctest_header)
    target_compile_definitions(mge_cli_tests PRIVATE
        MGE_CLI_GOLDEN_DIR="${miniGameEngine_SOURCE_DIR}/tools/mge/tests/golden"
        MGE_CLI_VALIDATE_DIR="${miniGameEngine_SOURCE_DIR}/tools/mge/tests/validate"
        MGE_SOURCE_DIR="${miniGameEngine_SOURCE_DIR}"
    )
    mge_set_warnings(mge_cli_tests)
    doctest_discover_tests(mge_cli_tests TEST_PREFIX "cli: ")
endif()

# mge inspect end to end (#360): runs the headless smoke game and summarizes its inspection file
if(MGE_BUILD_CLI AND TARGET headless_smoke)
    add_test(NAME "cli: mge inspect headless_smoke"
             COMMAND mge inspect --binary $<TARGET_FILE:headless_smoke> --frame 10
                     --out ${CMAKE_CURRENT_BINARY_DIR}/inspect-headless.json
             WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/smoke-cwd)
    set_tests_properties("cli: mge inspect headless_smoke" PROPERTIES
        TIMEOUT 120 PASS_REGULAR_EXPRESSION "Frame 10 \\| headless.*Entities: [0-9]+.*Profiler")
endif()

# Metal shaders: no Mac needed (the slots, not the pictures)
add_test(NAME "shaders: Metal resources in the slots SDL GPU binds to"
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_msl_bindings.cmake)

# --- C API (mge_c) tests in pure C99 (no doctest) ---
if(MGE_BUILD_MODULES)
    add_executable(mge_c_tests
        c/test_c_main.c
        c/test_c_lifecycle.c
        c/test_c_ecs.c
        c/test_c_scene.c
        c/test_c_input.c
        c/test_c_audio.c
        c/test_c_fx.c
        c/test_c_ui.c
        c/test_c_voxel.c
        c/test_c_model.c
        c/test_c_acting.c
        c/test_c_staging.c
        c/test_c_camera_motion.c
        c/test_c_render.c
        c/test_c_views.c
        c/test_c_lights.c
        c/test_c_decals.c
        c/test_c_terrain.c
        c/test_c_water.c
        c/test_c_crash.c
        c/test_c_replay.c
        c/test_c_touch.c
        c/test_c_accessibility.c
        c/test_c_fonts.c
        c/test_c_video.c
        c/test_c_rigs.c
        c/test_c_services.c
        c/test_c_fog.c
        c/test_c_lights2d.c
        c/read_png.cpp
        c/test_c_safety.c
        c/test_c_nav.c
        c/test_c_physics.c
        c/test_c_physics2d.c
        c/test_c_vehicle.c
        c/test_c_soft_body.c
        c/test_c_abilities.c
        c/test_c_items.c
        c/test_c_quests.c
        c/test_c_strategy.c
        c/test_c_attributes.c
        c/test_c_worlds.c
    )
    set_target_properties(mge_c_tests PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
    target_include_directories(mge_c_tests PRIVATE ${miniGameEngine_SOURCE_DIR}/src)
    target_link_libraries(mge_c_tests PRIVATE mge::c mge::procgen)
    mge_set_warnings(mge_c_tests)

    add_test(NAME "c:lifecycle: headless lifecycle and timers" COMMAND mge_c_tests lifecycle)
    add_test(NAME "c:ecs: dynamic component registration and systems" COMMAND mge_c_tests ecs)
    add_test(NAME "c:scene: runtime components in scene files" COMMAND mge_c_tests scene)
    add_test(NAME "c:input: action mapping and queries" COMMAND mge_c_tests input)
    add_test(NAME "c:gamepad: state, bindings and injection" COMMAND mge_c_tests gamepad)
    add_test(NAME "c:audio: offline render and sfx generation" COMMAND mge_c_tests audio)
    add_test(NAME "c:fx: particles, tweens, sequences, events and camera rigs" COMMAND mge_c_tests fx)
    add_test(NAME "c:ui: ui toolkit, dialogue and localization" COMMAND mge_c_tests ui)
    add_test(NAME "c:voxel: world, c generator and raycast" COMMAND mge_c_tests voxel)
    add_test(NAME "c:model: gltf models, animation and the animator" COMMAND mge_c_tests model)
    add_test(NAME "c:acting: overlays, gestures, faces and mouths" COMMAND mge_c_tests acting)
    add_test(NAME "c:staging: characters that go to their marks" COMMAND mge_c_tests staging)
    add_test(NAME "c:camera_motion: ways through points and cameras in the hand" COMMAND mge_c_tests camera_motion)
    add_test(NAME "c:render: post-processing, lights, shadows, sky and assets" COMMAND mge_c_tests render)
    add_test(NAME "c:views: split screen, mirrors and their arguments" COMMAND mge_c_tests views)
    # Named without "gpu:": it needs the offscreen driver, which the macOS job doesn't use
    add_test(NAME "c:views: two players, a map and a mirror on the GPU" COMMAND mge_c_tests views_gpu)
    set_tests_properties("c:views: two players, a map and a mirror on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=5,8:${CMAKE_CURRENT_BINARY_DIR}/capture-c-views")
    add_test(NAME "c:fx: particles on the GPU that collide with the scene" COMMAND mge_c_tests fx_gpu)
    set_tests_properties("c:fx: particles on the GPU that collide with the scene" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_DETERMINISTIC=1;MGE_CAPTURE=80:${CMAKE_CURRENT_BINARY_DIR}/capture-c-fx")
    add_test(NAME "c:render: TAA and motion blur on the GPU" COMMAND mge_c_tests motion_gpu)
    set_tests_properties("c:render: TAA and motion blur on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_DETERMINISTIC=1;MGE_CAPTURE=6,7:${CMAKE_CURRENT_BINARY_DIR}/capture-c-motion")
    add_test(NAME "c:lights: 196 point lights on the GPU" COMMAND mge_c_tests lights_gpu)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/capture-c ${CMAKE_CURRENT_BINARY_DIR}/capture-c-views
        ${CMAKE_CURRENT_BINARY_DIR}/capture-c-fx ${CMAKE_CURRENT_BINARY_DIR}/capture-c-motion
        ${CMAKE_CURRENT_BINARY_DIR}/capture-c-decals ${CMAKE_CURRENT_BINARY_DIR}/capture-c-terrain
        ${CMAKE_CURRENT_BINARY_DIR}/capture-c-water ${CMAKE_CURRENT_BINARY_DIR}/capture-c-fog ${CMAKE_CURRENT_BINARY_DIR}/capture-c-lights2d
        ${CMAKE_CURRENT_BINARY_DIR}/capture-c-rigs)
    set_tests_properties("c:lights: 196 point lights on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=2:${CMAKE_CURRENT_BINARY_DIR}/capture-c")
    add_test(NAME "c:decals: components, placing and lifetime" COMMAND mge_c_tests decals)
    add_test(NAME "c:decals: on a floor on the GPU" COMMAND mge_c_tests decals_gpu)
    set_tests_properties("c:decals: on a floor on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=3:${CMAKE_CURRENT_BINARY_DIR}/capture-c-decals")
    add_test(NAME "c:crash: reports, notes and the folder of the player" COMMAND mge_c_tests crash)
    set_tests_properties("c:crash: reports, notes and the folder of the player" PROPERTIES
        ENVIRONMENT "MGE_USER_DATA_DIR=${CMAKE_CURRENT_BINARY_DIR}/user-data-c;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    add_test(NAME "c:replay: recorded, played and another state" COMMAND mge_c_tests replay)
    set_tests_properties("c:replay: recorded, played and another state" PROPERTIES
        ENVIRONMENT "MGE_USER_DATA_DIR=${CMAKE_CURRENT_BINARY_DIR}/user-data-c;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1")
    add_test(NAME "c:touch: fingers, gestures and controls on the screen" COMMAND mge_c_tests touch)
    add_test(NAME "c:accessibility: colour vision, size of the text and subtitles" COMMAND mge_c_tests accessibility)
    add_test(NAME "c:fonts: loading, measuring, outlines and the font of the UI" COMMAND mge_c_tests fonts)
    add_test(NAME "c:services: achievements, statistics, scores and files" COMMAND mge_c_tests services)
    add_test(NAME "c:rigs: 2D characters: clips, pieces, goals and events" COMMAND mge_c_tests rigs)
    add_test(NAME "c:rigs: drawn on the GPU" COMMAND mge_c_tests rigs_gpu)
    set_tests_properties("c:rigs: drawn on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=3:${CMAKE_CURRENT_BINARY_DIR}/capture-c-rigs")
    if(MGE_VIDEO)
        add_test(NAME "c:video: opening, playing, jumping and the end" COMMAND mge_c_tests video)
    endif()
    add_test(NAME "c:water: waves, probes and settings" COMMAND mge_c_tests water)
    add_test(NAME "c:water: a pool and a mirror on the GPU" COMMAND mge_c_tests water_gpu)
    set_tests_properties("c:water: a pool and a mirror on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=3:${CMAKE_CURRENT_BINARY_DIR}/capture-c-water")
    add_test(NAME "c:lights2d: lights, shapes and tiles" COMMAND mge_c_tests lights2d)
    add_test(NAME "c:lights2d: lit sprites on the GPU" COMMAND mge_c_tests lights2d_gpu)
    set_tests_properties("c:lights2d: lit sprites on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=3:${CMAKE_CURRENT_BINARY_DIR}/capture-c-lights2d")
    add_test(NAME "c:fog: settings" COMMAND mge_c_tests fog)
    add_test(NAME "c:fog: smoke in front of boxes on the GPU" COMMAND mge_c_tests fog_gpu)
    set_tests_properties("c:fog: smoke in front of boxes on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=3:${CMAKE_CURRENT_BINARY_DIR}/capture-c-fog")
    add_test(NAME "c:terrain: heights, layers and standing on it" COMMAND mge_c_tests terrain)
    add_test(NAME "c:terrain: painted on the GPU" COMMAND mge_c_tests terrain_gpu)
    set_tests_properties("c:terrain: painted on the GPU" PROPERTIES
        LABELS gpu SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "Validation Error"
        ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=0:abort_on_error=1;MGE_CAPTURE=3:${CMAKE_CURRENT_BINARY_DIR}/capture-c-terrain")
    add_test(NAME "c:safety: safe gpu resource release on shutdown" COMMAND mge_c_tests safety)
    add_test(NAME "c:nav: navmesh, grid paths and flow fields" COMMAND mge_c_tests nav)
    add_test(NAME "c:physics: rigid bodies that rotate" COMMAND mge_c_tests physics)
    add_test(NAME "c:physics2d: 2d rigid bodies, tiles and joints" COMMAND mge_c_tests physics2d)
    add_test(NAME "c:vehicle: forces, raycasts, a car and its camera" COMMAND mge_c_tests vehicle)
    add_test(NAME "c:soft_body: ropes, cloths and their meshes" COMMAND mge_c_tests soft_body)
    add_test(NAME "c:abilities: abilities, effects and tags from data" COMMAND mge_c_tests abilities)
    add_test(NAME "c:items: inventories, equipment and items from data" COMMAND mge_c_tests items)
    add_test(NAME "c:quests: objectives, failure and dialogues" COMMAND mge_c_tests quests)
    add_test(NAME "c:strategy: fog of war, selection and group orders" COMMAND mge_c_tests strategy)
    add_test(NAME "c:attributes: attributes, modifiers and their changes" COMMAND mge_c_tests attributes)
    add_test(NAME "c:worlds: networking, replication, large worlds and jolt" COMMAND mge_c_tests worlds)
endif()
