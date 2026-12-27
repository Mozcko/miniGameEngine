#if defined(_WIN32)
#include <stdlib.h>
#define SET_ENV(name, value) _putenv_s(name, value)
#else
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* setenv */
#endif
#include <stdlib.h>
#define SET_ENV(name, value) setenv(name, value, 1)
#endif

#include "test_c.h"

/* Characters that go to their marks (#546) in a headless app */

typedef struct Staging {
    mge_model* body;
    mge_stage* stage;
    mge_navmesh* floor;
    mge_entity ana;
    int frame;
    int failures;
} Staging;

#define STAGE_CHECK(state, cond)                                                                             \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            fprintf(stderr, "FAIL at %s:%d: %s\n", __FILE__, __LINE__, #cond);                               \
            (state)->failures++;                                                                             \
        }                                                                                                    \
    } while (0)

static const float kDoor[3] = {3.0f, 0.0f, 0.0f};
static const float kBench[3] = {0.0f, 0.0f, 3.0f};

static bool is_at(mge_app* app, const Staging* s, float x, float z, float yaw) {
    mge_transform place;
    if (mge_transform_get(app, s->ana, &place) != MGE_OK) return false;
    const float ahead_x =
        2.0f * (place.rotation[0] * place.rotation[2] + place.rotation[1] * place.rotation[3]);
    const float radians = yaw * 3.14159265f / 180.0f;
    return fabsf(place.position[0] - x) < 1e-3f && fabsf(place.position[2] - z) < 1e-3f &&
           fabsf(ahead_x - sinf(radians)) < 1e-2f;
}

static void bad_calls(mge_app* app, Staging* s) {
    const mge_entity gone = MGE_NULL_ENTITY;
    const float nan3[3] = {nanf(""), 0.0f, 0.0f};
    STAGE_CHECK(s, mge_staging_walk(app, s->ana, s->stage, "door", NULL, 0) == MGE_ERROR_INVALID_HANDLE);
    STAGE_CHECK(s, mge_staging_setup(app, gone, NULL, NULL) == MGE_ERROR_INVALID_HANDLE);
    STAGE_CHECK(s, mge_staging_setup(app, s->ana, "Jump", NULL) == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_setup(app, s->ana, NULL, "Nose") == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_setup(app, s->ana, "Idle", NULL) == MGE_OK);
    STAGE_CHECK(s,
                mge_staging_walk(app, s->ana, s->stage, "door", NULL, 0) == MGE_ERROR_NOT_FOUND); /* How? */
    STAGE_CHECK(s, mge_staging_set_gait(app, s->ana, "walk", "Jump", 0) == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_set_gait(app, s->ana, "walk", "Spin", -1) == MGE_ERROR_INVALID_ARGUMENT);
    STAGE_CHECK(s, mge_staging_set_gait(app, s->ana, "walk", "Spin", 2.0f) == MGE_OK);
    STAGE_CHECK(s, mge_staging_set_pose(app, s->ana, "sit", NULL, "Jump", NULL, -1) == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_set_pose(app, s->ana, "sit", NULL, "Idle", NULL, 0.5f) == MGE_OK);
    STAGE_CHECK(s, mge_staging_walk(app, s->ana, s->stage, "window", NULL, 0) == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_walk(app, s->ana, s->stage, "door", "run", 0) == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_walk(app, s->ana, NULL, "door", NULL, 0) == MGE_ERROR_INVALID_ARGUMENT);
    STAGE_CHECK(s,
                mge_staging_walk_to(app, s->ana, NULL, nan3, NULL, 0, NULL, 0) == MGE_ERROR_INVALID_ARGUMENT);
    STAGE_CHECK(s, mge_staging_turn(app, s->ana, NULL, 0) == MGE_ERROR_INVALID_ARGUMENT);
    STAGE_CHECK(s, mge_staging_place(app, s->ana, s->stage, "window") == MGE_ERROR_NOT_FOUND);
    STAGE_CHECK(s, mge_staging_seconds_left(app, s->ana) == 0.0f && mge_staging_pose(app, s->ana) == NULL);

    /* Outside of the floor */
    const float outside[3] = {90.0f, 0.0f, 0.0f};
    STAGE_CHECK(s, mge_stage_set_floor(s->stage, s->floor) == MGE_OK);
    STAGE_CHECK(s, mge_staging_walk_to(app, s->ana, s->stage, outside, NULL, 0, NULL, 0) == MGE_ERROR);

    /* Nobody there: nothing happens */
    mge_staging_finish(app, gone);
    mge_staging_stop(app, gone);
}

static bool staging_init(mge_app* app, void* user) {
    Staging* s = (Staging*)user;
    s->body = mge_model_load_memory(app, test_c_skinned_gltf(), strlen(test_c_skinned_gltf()));
    STAGE_CHECK(s, s->body != NULL);
    s->ana = mge_model_instantiate(app, s->body);
    const float corners[12] = {-9, 0, -9, 9, 0, -9, -9, 0, 9, 9, 0, 9};
    const uint32_t triangles[6] = {0, 2, 1, 1, 2, 3};
    s->floor = mge_navmesh_build(corners, 4, triangles, 6, 0.0f);
    STAGE_CHECK(s, s->floor != NULL);
    s->stage = mge_stage_create();
    STAGE_CHECK(s, mge_stage_set_mark(s->stage, "door", kDoor, 90.0f, NULL) == MGE_OK);
    STAGE_CHECK(s, mge_stage_set_mark(s->stage, "bench", kBench, -90.0f, "sit") == MGE_OK);
    STAGE_CHECK(s, mge_stage_set_mark(s->stage, NULL, kBench, 0.0f, NULL) == MGE_ERROR_INVALID_ARGUMENT);
    bad_calls(app, s);
    return s->failures == 0;
}

static void staging_update(mge_app* app, float dt, void* user) {
    Staging* s = (Staging*)user;
    (void)dt;
    switch (++s->frame) {
    case 1:
        STAGE_CHECK(s, mge_staging_walk(app, s->ana, s->stage, "door", NULL, 1.0f) == MGE_OK);
        STAGE_CHECK(s, fabsf(mge_staging_seconds_left(app, s->ana) - 1.0f) < 1e-4f);
        break;
    case 30: STAGE_CHECK(s, mge_staging_seconds_left(app, s->ana) > 0.4f); break;
    case 70:
        STAGE_CHECK(s, mge_staging_seconds_left(app, s->ana) == 0.0f);
        STAGE_CHECK(s, is_at(app, s, 3.0f, 0.0f, 90.0f));
        STAGE_CHECK(s, mge_staging_walk(app, s->ana, s->stage, "MARK_bench", "walk", 0.0f) == MGE_OK);
        STAGE_CHECK(s, strcmp(mge_staging_pose(app, s->ana), "sit") == 0);
        mge_staging_finish(app, s->ana);
        break;
    case 72:
        STAGE_CHECK(s, is_at(app, s, 0.0f, 3.0f, -90.0f));
        STAGE_CHECK(s, mge_staging_stand(app, s->ana) == MGE_OK);
        STAGE_CHECK(s, mge_staging_pose(app, s->ana) == NULL);
        mge_staging_finish(app, s->ana);
        break;
    case 74: {
        const float yaw = 180.0f;
        STAGE_CHECK(s, is_at(app, s, -0.5f, 3.0f, -90.0f)); /* In front of the bench */
        STAGE_CHECK(s, mge_staging_walk_to(app, s->ana, NULL, kDoor, &yaw, 0.0f, NULL, 0.5f) == MGE_OK);
        break;
    }
    case 110:
        STAGE_CHECK(s, is_at(app, s, 3.0f, 0.0f, 180.0f));
        STAGE_CHECK(s, mge_staging_turn(app, s->ana, kBench, 0.2f) == MGE_OK);
        break;
    case 125:
        STAGE_CHECK(s, is_at(app, s, 3.0f, 0.0f, -45.0f));
        STAGE_CHECK(s, mge_staging_place(app, s->ana, s->stage, "bench") == MGE_OK);
        break;
    case 127:
        STAGE_CHECK(s, is_at(app, s, 0.0f, 3.0f, -90.0f));
        mge_staging_stop(app, s->ana);
        STAGE_CHECK(s, mge_staging_pose(app, s->ana) == NULL);
        mge_app_request_stop(app);
        break;
    default: break;
    }
}

int test_c_staging(void) {
    Staging state;
    memset(&state, 0, sizeof(state));
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(config);
    config.title = "Test staging";
    config.headless = true;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(callbacks);
    callbacks.on_init = staging_init;
    callbacks.on_update = staging_update;
    callbacks.user_data = &state;
    SET_ENV("MGE_DETERMINISTIC", "1"); /* Each frame is 1/60 s */
    const int code = mge_app_run(&config, &callbacks);
    SET_ENV("MGE_DETERMINISTIC", "0");
    TEST_ASSERT_EQ(state.failures, 0);
    TEST_ASSERT_EQ(code, 0);
    TEST_ASSERT_EQ(state.frame, 127);
    mge_model_destroy(state.body);
    mge_navmesh_destroy(state.floor);
    mge_stage_destroy(state.stage);

    mge_stage_destroy(NULL);
    TEST_ASSERT_EQ(mge_stage_set_mark(NULL, "door", kDoor, 0.0f, NULL), MGE_ERROR_INVALID_HANDLE);
    TEST_ASSERT_EQ(mge_stage_set_floor(NULL, NULL), MGE_ERROR_INVALID_HANDLE);
    TEST_ASSERT(mge_staging_seconds_left(NULL, 0) == 0.0f);
    return 0;
}
