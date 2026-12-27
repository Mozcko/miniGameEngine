#include "test_c.h"

int main(int argc, char** argv) {
    const char* filter = (argc > 1) ? argv[1] : NULL;

    if (!filter || strcmp(filter, "lifecycle") == 0) {
        printf("Running test: c:lifecycle: headless lifecycle and timers\n");
        if (test_c_lifecycle() != 0) return 1;
    }

    if (!filter || strcmp(filter, "ecs") == 0) {
        printf("Running test: c:ecs: dynamic component and system registration\n");
        if (test_c_ecs() != 0) return 1;
    }

    if (!filter || strcmp(filter, "scene") == 0) {
        printf("Running test: c:scene: runtime components in scene files\n");
        if (test_c_scene() != 0) return 1;
    }

    if (!filter || strcmp(filter, "input") == 0) {
        printf("Running test: c:input: action mapping and queries\n");
        if (test_c_input() != 0) return 1;
    }

    if (!filter || strcmp(filter, "gamepad") == 0) {
        printf("Running test: c:gamepad: state, bindings and injection\n");
        if (test_c_gamepad() != 0) return 1;
    }

    if (!filter || strcmp(filter, "audio") == 0) {
        printf("Running test: c:audio: offline rendering and SFX generation\n");
        if (test_c_audio() != 0) return 1;
    }

    if (!filter || strcmp(filter, "fx") == 0) {
        printf("Running test: c:fx: particles, tweens, sequences, events and camera rigs\n");
        if (test_c_fx() != 0) return 1;
    }

    if (!filter || strcmp(filter, "ui") == 0) {
        printf("Running test: c:ui: UI toolkit, dialogue and localization\n");
        if (test_c_ui() != 0) return 1;
    }

    if (!filter || strcmp(filter, "voxel") == 0) {
        printf("Running test: c:voxel: world, C generator, and raycast\n");
        if (test_c_voxel() != 0) return 1;
    }

    if (!filter || strcmp(filter, "nav") == 0) {
        printf("Running test: c:nav: navmesh, grid paths and flow fields\n");
        if (test_c_nav() != 0) return 1;
    }

    if (!filter || strcmp(filter, "physics") == 0) {
        printf("Running test: c:physics: rigid bodies that rotate\n");
        if (test_c_physics() != 0) return 1;
    }

    if (!filter || strcmp(filter, "physics2d") == 0) {
        printf("Running test: c:physics2d: 2D rigid bodies, tiles and joints\n");
        if (test_c_physics2d() != 0) return 1;
    }

    if (!filter || strcmp(filter, "vehicle") == 0) {
        printf("Running test: c:vehicle: forces, raycasts, a car and its camera\n");
        if (test_c_vehicle() != 0) return 1;
    }

    if (!filter || strcmp(filter, "soft_body") == 0) {
        printf("Running test: c:soft_body: ropes, cloths and their meshes\n");
        if (test_c_soft_body() != 0) return 1;
    }

    if (!filter || strcmp(filter, "abilities") == 0) {
        printf("Running test: c:abilities: abilities, effects and tags from data\n");
        if (test_c_abilities() != 0) return 1;
    }
    if (!filter || strcmp(filter, "items") == 0) {
        printf("Running test: c:items: inventories, equipment and items from data\n");
        if (test_c_items() != 0) return 1;
    }
    if (!filter || strcmp(filter, "quests") == 0) {
        printf("Running test: c:quests: objectives, failure and dialogues\n");
        if (test_c_quests() != 0) return 1;
    }
    if (!filter || strcmp(filter, "strategy") == 0) {
        printf("Running test: c:strategy: fog of war, selection and group orders\n");
        if (test_c_strategy() != 0) return 1;
    }
    if (!filter || strcmp(filter, "attributes") == 0) {
        printf("Running test: c:attributes: attributes, modifiers and their changes\n");
        if (test_c_attributes() != 0) return 1;
    }

    if (!filter || strcmp(filter, "worlds") == 0) {
        printf("Running test: c:worlds: networking, replication, large worlds and Jolt\n");
        if (test_c_worlds() != 0) return 1;
    }

    if (!filter || strcmp(filter, "acting") == 0) {
        printf("Running test: c:acting: overlays, gestures, faces and mouths\n");
        if (test_c_acting() != 0) return 1;
    }
    if (!filter || strcmp(filter, "camera_motion") == 0) {
        printf("Running test: c:camera_motion: ways through points and cameras in the hand\n");
        if (test_c_camera_motion() != 0) return 1;
    }
    if (!filter || strcmp(filter, "staging") == 0) {
        printf("Running test: c:staging: characters that go to their marks\n");
        if (test_c_staging() != 0) return 1;
    }
    if (!filter || strcmp(filter, "model") == 0) {
        printf("Running test: c:model: glTF models, animation and the Animator\n");
        if (test_c_model() != 0) return 1;
    }

    if (!filter || strcmp(filter, "decals") == 0) {
        printf("Running test: c:decals: components, placing and lifetime\n");
        if (test_c_decals() != 0) return 1;
    }

    if (!filter || strcmp(filter, "lights2d") == 0) {
        printf("Running test: c:lights2d: lights, shapes and tiles\n");
        if (test_c_lights2d() != 0) return 1;
    }
    if (!filter || strcmp(filter, "fog") == 0) {
        printf("Running test: c:fog: settings\n");
        if (test_c_fog() != 0) return 1;
    }
    if (!filter || strcmp(filter, "crash") == 0) {
        printf("Running test: c:crash: reports, notes and the folder of the player\n");
        if (test_c_crash_reports() != 0) return 1;
    }
    if (!filter || strcmp(filter, "replay") == 0) {
        printf("Running test: c:replay: recorded, played and another state\n");
        if (test_c_replays() != 0) return 1;
    }
    if (!filter || strcmp(filter, "touch") == 0) {
        printf("Running test: c:touch: fingers, gestures and controls on the screen\n");
        if (test_c_touch() != 0) return 1;
    }
    if (!filter || strcmp(filter, "accessibility") == 0) {
        printf("Running test: c:accessibility: colour vision, size of the text and subtitles\n");
        if (test_c_accessibility() != 0) return 1;
    }
    if (!filter || strcmp(filter, "fonts") == 0) {
        printf("Running test: c:fonts: loading, measuring, outlines and the font of the UI\n");
        if (test_c_fonts() != 0) return 1;
    }
    if (!filter || strcmp(filter, "services") == 0) {
        printf("Running test: c:services: achievements, statistics, scores and files\n");
        if (test_c_services() != 0) return 1;
    }
    if (!filter || strcmp(filter, "rigs") == 0) {
        printf("Running test: c:rigs: 2D characters: clips, pieces, goals and events\n");
        if (test_c_rigs() != 0) return 1;
    }
    if (filter && strcmp(filter, "video") == 0) { /* Not in builds with -DMGE_VIDEO=OFF */
        printf("Running test: c:video: opening, playing, jumping and the end\n");
        if (test_c_video() != 0) return 1;
    }
    if (!filter || strcmp(filter, "water") == 0) {
        printf("Running test: c:water: waves, probes and settings\n");
        if (test_c_water() != 0) return 1;
    }
    if (!filter || strcmp(filter, "terrain") == 0) {
        printf("Running test: c:terrain: heights, layers and standing on it\n");
        if (test_c_terrain() != 0) return 1;
    }

    if (!filter || strcmp(filter, "render") == 0) {
        printf("Running test: c:render: post-processing, lights, shadows, sky and assets\n");
        if (test_c_render() != 0) return 1;
    }

    if (!filter || strcmp(filter, "views") == 0) {
        printf("Running test: c:views: split screen, mirrors and their arguments\n");
        if (test_c_views() != 0) return 1;
    }

    /* Only by name: it needs a GPU (77 = skipped) */
    if (filter && strcmp(filter, "views_gpu") == 0) return test_c_views_gpu();
    if (filter && strcmp(filter, "fx_gpu") == 0) return test_c_fx_gpu();
    if (filter && strcmp(filter, "motion_gpu") == 0) return test_c_motion_gpu();
    if (filter && strcmp(filter, "decals_gpu") == 0) return test_c_decals_gpu();
    if (filter && strcmp(filter, "water_gpu") == 0) return test_c_water_gpu();
    if (filter && strcmp(filter, "fog_gpu") == 0) return test_c_fog_gpu();
    if (filter && strcmp(filter, "lights2d_gpu") == 0) return test_c_lights2d_gpu();
    if (filter && strcmp(filter, "rigs_gpu") == 0) return test_c_rigs_gpu();
    if (filter && strcmp(filter, "terrain_gpu") == 0) return test_c_terrain_gpu();
    if (filter && strcmp(filter, "lights_gpu") == 0) return test_c_lights_gpu();

    if (!filter || strcmp(filter, "safety") == 0) {
        printf("Running test: c:safety: safe GPU resource release on shutdown\n");
        if (test_c_safety() != 0) return 1;
    }

    printf("All C tests passed successfully.\n");
    return 0;
}
