#include "test_c.h"

/* Ropes and cloths (#512) */

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            *result = (code);                                                                                \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static bool on_init_soft_body(mge_app* app, void* user_data) {
    int* result = (int*)user_data;
    const float dt = 1.0f / 60.0f;
    mge_physics_world* physics = mge_physics_world_create(NULL);

    mge_soft_body_desc desc;
    mge_soft_body_desc_default(&desc);
    CHECK(desc.struct_size == sizeof(desc) && desc.radius == 0.02f && desc.friction == 0.5f && desc.can_sleep,
          1);

    /* A rope between the world and something that moves */
    mge_transform transform = {{2.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};
    mge_entity hook = mge_entity_create(app);
    mge_transform_set(app, hook, &transform);
    mge_entity rope = mge_entity_create(app);
    const float from[3] = {0.0f, 5.0f, 0.0f}, to[3] = {2.0f, 5.0f, 0.0f};
    CHECK(mge_soft_body_set_rope(app, rope, from, to, 21, 3.0f, NULL) == MGE_OK, 2);
    CHECK(mge_soft_body_has(app, rope) && !mge_soft_body_has(app, hook), 3);
    CHECK(mge_soft_body_pin(app, rope, 0, MGE_NULL_ENTITY) == MGE_OK, 4);
    CHECK(mge_soft_body_pin(app, rope, 20, hook) == MGE_OK, 5);
    CHECK(mge_soft_body_pin(app, rope, 21, hook) == MGE_ERROR_INVALID_ARGUMENT, 6);
    CHECK(mge_soft_body_pin(app, rope, 1, rope) == MGE_ERROR_INVALID_HANDLE, 7); /* It has no Transform */
    CHECK(mge_soft_body_pin(app, hook, 0, MGE_NULL_ENTITY) == MGE_ERROR_NOT_FOUND, 8);

    transform.position[1] = 7.0f;
    mge_transform_set(app, hook, &transform);
    for (int i = 0; i < 120; ++i) {
        CHECK(mge_physics_world_step(physics, app, NULL, dt) == MGE_OK, 9);
    }
    float points[21][3];
    CHECK(mge_soft_body_positions(app, rope, NULL, 0) == 21, 10);
    CHECK(mge_soft_body_positions(app, rope, &points[0][0], 21) == 21, 11);
    CHECK(fabsf(points[0][1] - 5.0f) < 1e-3f && fabsf(points[20][1] - 7.0f) < 1e-3f, 12);
    CHECK(points[10][1] < 5.9f, 13); /* It hangs below the line between its ends */
    float length = 0.0f;
    for (int i = 0; i < 20; ++i) {
        const float x = points[i + 1][0] - points[i][0], y = points[i + 1][1] - points[i][1],
                    z = points[i + 1][2] - points[i][2];
        length += sqrtf(x * x + y * y + z * z);
    }
    CHECK(fabsf(length - 3.0f) < 0.05f, 14);
    points[1][0] = 77.0f;
    CHECK(mge_soft_body_positions(app, rope, &points[0][0], 1) == 21 && points[1][0] == 77.0f, 15);

    mge_soft_body_state state;
    state.struct_size = sizeof(state);
    CHECK(mge_soft_body_get_state(app, rope, &state) == MGE_OK, 16);
    CHECK(state.columns == 21 && state.rows == 1 && state.pins == 2, 17);
    CHECK(mge_soft_body_unpin(app, rope, 20) == MGE_OK, 18);
    CHECK(mge_soft_body_unpin(app, rope, 20) == MGE_ERROR_NOT_FOUND, 19);

    /* Settings of one that is there: it stands still in the air */
    const float up[3] = {0.0f, 10.0f, 0.0f};
    desc.gravity_scale = 0.0f;
    desc.damping = 100.0f;
    CHECK(mge_soft_body_set_desc(app, rope, &desc) == MGE_OK, 20);
    CHECK(mge_soft_body_shift(app, rope, up) == MGE_OK, 21);
    for (int i = 0; i < 60; ++i) {
        mge_physics_world_step(physics, app, NULL, dt);
    }
    mge_soft_body_positions(app, rope, &points[0][0], 21);
    CHECK(fabsf(points[0][1] - 15.0f) < 1e-3f && points[8][1] > 14.0f, 22);
    CHECK(mge_soft_body_wake(app, rope) == MGE_OK && mge_soft_body_wake(app, hook) == MGE_ERROR_NOT_FOUND,
          23);

    /* A flag: wind takes it along */
    mge_entity flag = mge_entity_create(app);
    const float corner[3] = {0.0f, 3.0f, 0.0f}, right[3] = {0.0f, 0.0f, 1.0f}, down[3] = {0.0f, -1.0f, 0.0f};
    CHECK(mge_soft_body_set_cloth(app, flag, corner, right, down, 9, 7, NULL) == MGE_OK, 24);
    mge_soft_body_pin(app, flag, 0, MGE_NULL_ENTITY);
    mge_soft_body_pin(app, flag, 6 * 9, MGE_NULL_ENTITY);
    const float wind[3] = {15.0f, 0.0f, 0.0f};
    CHECK(mge_physics_world_set_wind(physics, wind) == MGE_OK, 25);
    CHECK(mge_physics_world_set_soft_substeps(physics, 10) == MGE_OK, 26);
    for (int i = 0; i < 90; ++i) {
        mge_physics_world_step(physics, app, NULL, dt);
    }
    float cloth[63][3];
    CHECK(mge_soft_body_positions(app, flag, &cloth[0][0], 63) == 63, 27);
    CHECK(cloth[8][0] > 0.4f && fabsf(cloth[0][0]) < 1e-3f, 28);

    /* Its mesh. Headless it isn't drawn, but it is made all the same. */
    mge_soft_mesh_options options;
    mge_soft_mesh_options_default(&options);
    CHECK(options.sides == 8 && options.color[3] == 1.0f && options.uv_scale[0] == 1.0f, 29);
    mge_mesh* mesh = mge_mesh_create_dynamic(app);
    CHECK(mesh != NULL && mge_soft_body_update_mesh(app, flag, mesh, 0.5f, NULL) == MGE_OK, 30);
    CHECK(mge_soft_body_update_mesh(app, rope, mesh, 0.5f, &options) == MGE_OK, 31);
    CHECK(mge_soft_body_update_mesh(app, hook, mesh, 0.5f, NULL) == MGE_ERROR_NOT_FOUND, 32);
    options.struct_size = 0;
    CHECK(mge_soft_body_update_mesh(app, rope, mesh, 0.5f, &options) == MGE_ERROR_INVALID_ARGUMENT, 33);
    mge_mesh_destroy(mesh);
    mesh = mge_mesh_create_cube(app, 1.0f);
    CHECK(mge_soft_body_update_mesh(app, rope, mesh, 0.5f, NULL) == MGE_ERROR_INVALID_ARGUMENT, 34);
    mge_mesh_destroy(mesh);

    /* What isn't valid */
    CHECK(mge_soft_body_set_rope(app, rope, from, to, 1, 0.0f, NULL) == MGE_ERROR_INVALID_ARGUMENT, 40);
    CHECK(mge_soft_body_set_rope(app, rope, from, to, 5, -1.0f, NULL) == MGE_ERROR_INVALID_ARGUMENT, 41);
    CHECK(mge_soft_body_set_rope(app, MGE_NULL_ENTITY, from, to, 5, 0.0f, NULL) == MGE_ERROR_INVALID_HANDLE,
          42);
    CHECK(mge_soft_body_set_cloth(app, flag, corner, right, down, 70000, 70000, NULL) ==
              MGE_ERROR_INVALID_ARGUMENT,
          43);
    desc.struct_size = 0;
    CHECK(mge_soft_body_set_rope(app, rope, from, to, 5, 0.0f, &desc) == MGE_ERROR_INVALID_ARGUMENT, 44);
    CHECK(mge_physics_world_set_wind(physics, NULL) == MGE_ERROR_INVALID_ARGUMENT, 45);
    CHECK(mge_physics_world_set_soft_substeps(physics, 0) == MGE_ERROR_INVALID_ARGUMENT, 46);
    CHECK(mge_soft_body_positions(NULL, rope, &points[0][0], 21) == 0, 47);

    mge_soft_body_remove(app, rope);
    mge_soft_body_remove(app, rope);
    CHECK(!mge_soft_body_has(app, rope), 48);
    mge_physics_world_destroy(physics);
    *result = 0;
    return true;
}

int test_c_soft_body(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 2;

    int testResult = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_soft_body;
    callbacks.user_data = &testResult;

    mge_app_run(&config, &callbacks);
    if (testResult != 0) printf("  check %d\n", testResult);
    TEST_ASSERT_EQ(testResult, 0);
    return 0;
}
