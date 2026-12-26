/* 2D characters on skeletons (#534), headless: clips, layers, pieces, goals and events */
#include "test_c.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool near_to(float a, float b) {
    return fabsf(a - b) < 0.01f;
}

int test_c_rigs(void) {
    static const char* const skeleton =
        "{\"frameRate\":10,\"armature\":[{\"name\":\"arm\",\"bone\":[{\"name\":\"root\"},"
        "{\"name\":\"hand\",\"parent\":\"root\",\"length\":10,\"transform\":{\"x\":20}}],"
        "\"animation\":[{\"name\":\"point\",\"duration\":10,\"playTimes\":1}]}]}";
    mge_rig* rig;
    mge_rig* parsed;
    mge_rig_player* fox;
    mge_rig_player* arm;
    mge_rig_play_params params;
    mge_rig_goal goal;
    mge_rig_place place;
    float at[2];
    float tip[2];
    float x, y;
    const float red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    int i, steps;

    TEST_ASSERT(mge_rig_load("rigs/missing_ske.json", NULL) == NULL && strlen(mge_last_error()) > 0);
    TEST_ASSERT(mge_rig_load(NULL, NULL) == NULL && mge_rig_parse(NULL, NULL, NULL) == NULL);
    TEST_ASSERT(mge_rig_parse("{", NULL, NULL) == NULL && strlen(mge_last_error()) > 15);
    TEST_ASSERT(mge_rig_load("rigs/fox_ske.json", "bear") == NULL);

    rig = mge_rig_load("rigs/fox_ske.json", NULL);
    TEST_ASSERT(rig != NULL);
    TEST_ASSERT(strcmp(mge_rig_texture(rig), "rigs/fox_tex.png") == 0);
    TEST_ASSERT(mge_rig_clip_count(rig) == 5 && strcmp(mge_rig_clip_name(rig, 0), "idle") == 0);
    TEST_ASSERT(mge_rig_clip_duration(rig, 0) > 1.0f && mge_rig_clip_duration(rig, 5) == 0.0f);
    TEST_ASSERT(mge_rig_clip_name(rig, -1) == NULL && mge_rig_clip_name(rig, 5) == NULL);
    TEST_ASSERT(mge_rig_skin_count(rig) == 2 && strcmp(mge_rig_skin_name(rig, 1), "arctic") == 0);

    fox = mge_rig_player_create(rig);
    mge_rig_destroy(rig); /* The player keeps what it needs */
    TEST_ASSERT(fox != NULL && strcmp(mge_rig_player_clip(fox, 0), "idle") == 0);
    TEST_ASSERT(mge_rig_player_clip(fox, 1) == NULL && mge_rig_player_finished(fox, 1));

    mge_rig_play_params_default(&params);
    TEST_ASSERT(params.fade < 0.0f && params.speed == 1.0f && params.loop == -1 && params.joint == NULL);
    TEST_ASSERT(mge_rig_player_play(fox, "run", NULL) == MGE_OK);
    TEST_ASSERT(mge_rig_player_play(fox, "swim", NULL) == MGE_ERROR_NOT_FOUND);
    params.layer = 1;
    params.joint = "wing";
    TEST_ASSERT(mge_rig_player_play(fox, "wave", &params) == MGE_ERROR_NOT_FOUND);
    params.joint = "body";
    TEST_ASSERT(mge_rig_player_play(fox, "wave", &params) == MGE_OK);
    params.struct_size = 0;
    TEST_ASSERT(mge_rig_player_play(fox, "wave", &params) == MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(strcmp(mge_rig_player_clip(fox, 1), "wave") == 0);
    steps = 0;
    for (i = 0; i < 60; i++) {
        mge_rig_player_update(fox, 1.0f / 60.0f);
        if (mge_rig_player_fired(fox, "step")) {
            steps++;
            TEST_ASSERT(mge_rig_player_event_count(fox) > 0 && mge_rig_player_event(fox, 0) != NULL);
        }
    }
    TEST_ASSERT(steps >= 2);
    TEST_ASSERT(mge_rig_player_event(fox, -1) == NULL && mge_rig_player_event(fox, 99) == NULL);
    mge_rig_player_set_speed(fox, 0.0f, 0);
    mge_rig_player_set_time(fox, 0.25f, 0);
    mge_rig_player_update(fox, 0.1f);
    TEST_ASSERT(near_to(mge_rig_player_time(fox, 0), 0.25f));
    mge_rig_player_stop(fox, 1, 0.0f);
    mge_rig_player_update(fox, 0.1f);
    TEST_ASSERT(mge_rig_player_clip(fox, 1) == NULL);

    TEST_ASSERT(mge_rig_player_set_skin(fox, "arctic") == MGE_OK);
    TEST_ASSERT(mge_rig_player_set_skin(fox, "desert") == MGE_ERROR_NOT_FOUND);
    TEST_ASSERT(mge_rig_player_set_piece(fox, "lantern", "") == MGE_OK);
    TEST_ASSERT(mge_rig_player_set_piece(fox, "lantern", "sword") == MGE_ERROR_NOT_FOUND);
    TEST_ASSERT(mge_rig_player_set_piece(fox, "lantern", NULL) == MGE_OK);
    TEST_ASSERT(mge_rig_player_set_piece(fox, "hat", NULL) == MGE_ERROR_NOT_FOUND);
    TEST_ASSERT(mge_rig_player_set_color(fox, "eye", red) == MGE_OK);
    TEST_ASSERT(mge_rig_player_set_color(fox, "eye", NULL) == MGE_ERROR_INVALID_ARGUMENT);
    mge_rig_player_destroy(fox);

    /* One bone of 10 at (20, 0) that points to the right */
    parsed = mge_rig_parse(skeleton, NULL, "arm");
    TEST_ASSERT(parsed != NULL && strcmp(mge_rig_texture(parsed), "") == 0);
    arm = mge_rig_player_create(parsed);
    mge_rig_player_update(arm, 0.0f);
    TEST_ASSERT(mge_rig_player_joint(arm, "hand", NULL, at, tip));
    TEST_ASSERT(near_to(at[0], 20.0f) && near_to(at[1], 0.0f) && near_to(tip[0], 30.0f));
    TEST_ASSERT(!mge_rig_player_joint(arm, "foot", NULL, at, tip));
    mge_rig_place_default(&place);
    TEST_ASSERT(place.scale[0] == 1.0f && place.tint[3] == 1.0f && !place.nearest);
    place.position[0] = 100.0f;
    place.position[1] = 50.0f;
    place.scale[0] = -2.0f;
    place.scale[1] = 2.0f;
    TEST_ASSERT(mge_rig_player_joint(arm, "hand", &place, at, NULL));
    TEST_ASSERT(near_to(at[0], 60.0f) && near_to(at[1], 50.0f));
    mge_rig_to_local(&place, 60.0f, 90.0f, &x, &y);
    TEST_ASSERT(near_to(x, 20.0f) && near_to(y, 20.0f));

    mge_rig_goal_default(&goal);
    TEST_ASSERT(goal.weight == 1.0f && goal.max_turn > 3.0f && goal.bend_positive);
    goal.target[0] = x;
    goal.target[1] = y;
    TEST_ASSERT(mge_rig_player_set_goal(arm, "hand", &goal) == MGE_OK);
    TEST_ASSERT(mge_rig_player_set_goal(arm, "foot", &goal) == MGE_ERROR_NOT_FOUND);
    mge_rig_player_update(arm, 0.0f);
    TEST_ASSERT(mge_rig_player_joint(arm, "hand", NULL, NULL, tip));
    TEST_ASSERT(near_to(tip[0], 20.0f) && near_to(tip[1], 10.0f)); /* Down */
    TEST_ASSERT(mge_rig_player_set_goal(arm, "hand", NULL) == MGE_OK);
    TEST_ASSERT(mge_rig_player_play(arm, "point", NULL) == MGE_OK);
    mge_rig_player_update(arm, 2.0f);
    TEST_ASSERT(mge_rig_player_finished(arm, 0));
    TEST_ASSERT(mge_rig_player_joint(arm, "hand", NULL, NULL, tip) && near_to(tip[0], 30.0f));

    mge_rig_player_destroy(arm);
    mge_rig_destroy(parsed);
    mge_rig_destroy(NULL);
    mge_rig_player_destroy(NULL);
    mge_rig_player_update(NULL, 0.1f);
    TEST_ASSERT(mge_rig_player_create(NULL) == NULL && mge_ui_rig(NULL, NULL, NULL, NULL) != MGE_OK);
    return 0;
}

#define PAPER_SIZE 64

typedef struct paper_state {
    mge_texture* white;
    mge_rig_player* paper;
    int result;
} paper_state;

/* One piece of 8 x 8 whose middle is in the joint */
static bool init_paper(mge_app* app, void* user) {
    static const char* const skeleton =
        "{\"frameRate\":10,\"armature\":[{\"name\":\"a\",\"bone\":[{\"name\":\"root\"}],"
        "\"slot\":[{\"name\":\"s\",\"parent\":\"root\"}],"
        "\"skin\":[{\"slot\":[{\"name\":\"s\",\"display\":[{\"name\":\"white\"}]}]}]}]}";
    static const char* const atlas =
        "{\"width\":8,\"height\":8,\"SubTexture\":[{\"name\":\"white\",\"x\":0,\"y\":0,\"width\":8,"
        "\"height\":8}]}";
    paper_state* s = (paper_state*)user;
    uint8_t white[8 * 8 * 4];
    mge_rig* rig = mge_rig_parse(skeleton, atlas, NULL);
    memset(white, 255, sizeof(white));
    s->white = mge_texture_create_rgba(app, 8, 8, white);
    s->paper = mge_rig_player_create(rig);
    mge_rig_destroy(rig);
    mge_rig_player_update(s->paper, 0.0f);
    s->result = s->white && s->paper ? 0 : 1;
    return true;
}

static void render_paper(mge_app* app, void* user) {
    paper_state* s = (paper_state*)user;
    mge_rig_place place;
    mge_rig_place_default(&place);
    place.position[0] = 20.0f;
    place.position[1] = 40.0f;
    place.scale[0] = 3.0f; /* 24 x 8, from (8, 36) to (32, 44) */
    place.tint[2] = 0.0f;
    if (mge_ui_rig(app, s->white, s->paper, &place) != MGE_OK) s->result = 2;
    place.struct_size = 0;
    if (mge_ui_rig(app, s->white, s->paper, &place) != MGE_ERROR_INVALID_ARGUMENT) s->result = 3;
}

int test_c_rigs_gpu(void) {
    const char* capture = getenv("MGE_CAPTURE");
    mge_app_config config;
    mge_app_callbacks callbacks;
    paper_state state;
    char path[1024];
    uint8_t* pixels;
    int code, x, y, width = 0, height = 0, yellow = 0, inside = 0;
    TEST_ASSERT(capture != NULL && strncmp(capture, "3:", 2) == 0);
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.width = config.height = PAPER_SIZE;
    config.max_frames = 4;
    config.modules = MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = init_paper;
    callbacks.on_render = render_paper;
    callbacks.user_data = &state;
    code = mge_app_run(&config, &callbacks);
    if (state.result == -1) return 77; /* No GPU */
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.result, 0);
    mge_texture_destroy(state.white);
    mge_rig_player_destroy(state.paper);

    snprintf(path, sizeof(path), "%s/frame_3.png", capture + 2);
    pixels = testReadPng(path, &width, &height);
    TEST_ASSERT(pixels != NULL);
    TEST_ASSERT(width == PAPER_SIZE && height == PAPER_SIZE);
    for (y = 0; y < PAPER_SIZE; y++) {
        for (x = 0; x < PAPER_SIZE; x++) {
            const uint8_t* p = pixels + (y * PAPER_SIZE + x) * 4;
            if (p[0] < 250 || p[1] < 250 || p[2] > 5) continue;
            yellow++;
            if (x >= 8 && x < 32 && y >= 36 && y < 44) inside++;
        }
    }
    free(pixels);
    printf("yellow pixels: %d, %d of them where they should be\n", yellow, inside);
    TEST_ASSERT(yellow == 24 * 8 && inside == yellow);
    return 0;
}
