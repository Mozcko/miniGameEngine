#include "test_c.h"

#include <math.h>

/* 2D rigid bodies (#510) */

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            *result = (code);                                                                                \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static mge_entity spawn(mge_app* app, const mge_body2d_desc* desc, float x, float y) {
    mge_transform transform = {{x, y, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};
    mge_entity entity = mge_entity_create(app);
    mge_transform_set(app, entity, &transform);
    mge_body2d_set_desc(app, entity, desc);
    return entity;
}

static mge_body2d_desc read_body(mge_app* app, mge_entity entity) {
    mge_body2d_desc desc;
    desc.struct_size = sizeof(desc);
    mge_body2d_get_desc(app, entity, &desc);
    return desc;
}

static bool close_to(float a, float b, float tolerance) {
    return fabsf(a - b) <= tolerance;
}

static bool on_init_physics2d(mge_app* app, void* user_data) {
    int* result = (int*)user_data;
    const float dt = 1.0f / 60.0f;
    int i;

    mge_body2d_desc box;
    mge_body2d_desc_default(&box, MGE_SHAPE2D_BOX);
    CHECK(box.struct_size == sizeof(box) && box.rotates && box.mass == 1.0f && box.half_extents[0] == 0.5f,
          1);

    /* Invalid calls */
    mge_entity empty = mge_entity_create(app);
    mge_body2d_desc wrong = box;
    CHECK(mge_body2d_set_desc(app, empty, NULL) == MGE_ERROR_INVALID_ARGUMENT, 2);
    CHECK(mge_body2d_set_velocity(app, empty, NULL, NULL) == MGE_ERROR_NOT_FOUND, 3);
    wrong.struct_size = 0;
    CHECK(mge_body2d_set_desc(app, empty, &wrong) == MGE_ERROR_INVALID_ARGUMENT, 4);
    wrong = box;
    wrong.shape = (mge_shape2d)99;
    CHECK(mge_body2d_set_desc(app, empty, &wrong) == MGE_ERROR_INVALID_ARGUMENT, 5);
    wrong.shape = MGE_SHAPE2D_POLYGON; /* Without corners */
    CHECK(mge_body2d_set_desc(app, empty, &wrong) == MGE_ERROR_INVALID_ARGUMENT, 6);
    CHECK(mge_physics2d_world_step(NULL, app, dt) == MGE_ERROR_INVALID_ARGUMENT, 7);

    /* A caller built with an older, shorter struct gets defaults for the rest */
    wrong = box;
    wrong.struct_size = offsetof(mge_body2d_desc, mass);
    wrong.mass = 77.0f;
    CHECK(mge_body2d_set_desc(app, empty, &wrong) == MGE_OK && read_body(app, empty).mass == 1.0f, 8);
    mge_body2d_remove(app, empty);
    CHECK(mge_body2d_wake(app, empty) == MGE_ERROR_NOT_FOUND, 9);

    /* 12 x 6 tiles: ground, a one-way platform and a slope at the end */
    uint8_t tiles[6 * 12] = {0};
    for (i = 0; i < 12; ++i) tiles[5 * 12 + i] = MGE_TILE2D_SOLID;
    tiles[2 * 12 + 2] = MGE_TILE2D_ONE_WAY;
    tiles[4 * 12 + 11] = MGE_TILE2D_SLOPE_UP;
    const float tile_size[2] = {1.0f, 1.0f};
    const float gravity[2] = {0.0f, 20.0f};
    mge_physics2d_world* world = mge_physics2d_world_create(gravity);
    tiles[0] = 200;
    CHECK(mge_physics2d_world_set_tiles(world, tiles, 12, 6, tile_size) == MGE_ERROR_INVALID_ARGUMENT, 10);
    tiles[0] = MGE_TILE2D_EMPTY;
    CHECK(mge_physics2d_world_set_tiles(world, tiles, 12, 6, tile_size) == MGE_OK, 11);
    CHECK(mge_physics2d_world_set_substeps(world, 0) == MGE_ERROR_INVALID_ARGUMENT, 12);
    CHECK(mge_physics2d_world_set_substeps(world, 6) == MGE_OK, 13);
    CHECK(mge_physics2d_world_set_unit(world, 0.0f) == MGE_ERROR_INVALID_ARGUMENT, 14);
    CHECK(mge_physics2d_world_set_unit(world, 1.0f) == MGE_OK, 15);
    CHECK(mge_physics2d_world_set_sleep(world, 0.05f, 0.25f) == MGE_OK, 16);

    mge_body2d_desc triangle;
    mge_body2d_desc_default(&triangle, MGE_SHAPE2D_POLYGON);
    const float corners[6] = {0.0f, -0.6f, 0.6f, 0.3f, -0.6f, 0.3f};
    for (i = 0; i < 6; ++i) triangle.corners[i] = corners[i];
    triangle.corner_count = 3;
    mge_entity on_platform = spawn(app, &triangle, 2.5f, 1.0f);
    mge_entity on_ground = spawn(app, &box, 6.0f, 4.5f);
    mge_body2d_desc sensor = box;
    sensor.is_trigger = true;
    sensor.mass = 0.0f;
    mge_entity trigger = spawn(app, &sensor, 2.5f, 1.8f);

    int32_t entered = 0;
    for (i = 0; i < 90; ++i) {
        mge_trigger2d_event event;
        CHECK(mge_physics2d_world_step(world, app, dt) == MGE_OK, 17);
        if (mge_physics2d_world_trigger_events(world, &event, 1) == 1) {
            CHECK(event.entered && event.trigger == trigger && event.other == on_platform, 18);
            ++entered;
        }
    }
    CHECK(entered == 1, 19);
    mge_transform transform;
    CHECK(mge_transform_get(app, on_platform, &transform) == MGE_OK, 20);
    CHECK(close_to(transform.position[1], 1.7f, 0.01f), 21);
    CHECK(read_body(app, on_platform).grounded && read_body(app, on_platform).corner_count == 3, 22);
    CHECK(mge_physics2d_world_sleeping_count(world) == 2 && read_body(app, on_ground).sleeping, 23);

    /* Rays: a body, and the ground beside it */
    const float down[2] = {0.0f, 1.0f};
    const float over_box[2] = {6.0f, 2.0f};
    const float over_ground[2] = {8.0f, 2.0f};
    mge_raycast2d_hit hit;
    CHECK(mge_physics2d_world_raycast(world, over_box, down, 10.0f, ~0u, &hit), 24);
    CHECK(hit.entity == on_ground && close_to(hit.distance, 2.0f, 0.01f) && hit.normal[1] == -1.0f, 25);
    CHECK(mge_physics2d_world_raycast(world, over_ground, down, 10.0f, ~0u, &hit), 26);
    CHECK(hit.entity == MGE_NULL_ENTITY && close_to(hit.point[1], 5.0f, 0.001f), 27);
    CHECK(!mge_physics2d_world_raycast(world, over_ground, down, 1.0f, ~0u, NULL), 28);

    /* A hit on the top corner makes it turn */
    const float impulse[2] = {3.0f, 0.0f};
    const float corner[2] = {6.0f, 4.0f};
    CHECK(mge_body2d_apply_impulse(app, on_ground, impulse, corner) == MGE_OK, 29);
    CHECK(close_to(read_body(app, on_ground).velocity[0], 3.0f, 0.001f), 30);
    CHECK(close_to(read_body(app, on_ground).angular_velocity, 9.0f, 0.01f), 31);
    const float still[2] = {0.0f, 0.0f};
    const float no_spin = 0.0f;
    CHECK(mge_body2d_set_velocity(app, on_ground, still, &no_spin) == MGE_OK, 32);

    /* Joints: a rod to the world, a door with a motor and a weld that breaks */
    mge_joint2d_desc desc;
    mge_joint2d_desc_default(&desc, MGE_JOINT2D_DISTANCE);
    CHECK(desc.struct_size == sizeof(desc) && desc.min_limit < 0.0f, 33);
    desc.anchor[0] = desc.anchor_b[0] = 4.0f;
    desc.anchor[1] = 2.0f;
    mge_body2d_desc ball;
    mge_body2d_desc_default(&ball, MGE_SHAPE2D_CIRCLE);
    ball.radius = 0.2f;
    mge_entity hanging = spawn(app, &ball, 4.0f, 2.0f);
    mge_joint rod = mge_joint2d_add(world, app, hanging, MGE_NULL_ENTITY, &desc);
    CHECK(rod != MGE_JOINT_INVALID && mge_joint2d_exists(world, rod), 34);

    mge_body2d_desc_default(&ball, MGE_SHAPE2D_CIRCLE);
    ball.radius = 0.2f;
    mge_entity wheel = spawn(app, &ball, 9.0f, 1.0f);
    mge_joint2d_desc_default(&desc, MGE_JOINT2D_REVOLUTE);
    desc.anchor[0] = 9.0f;
    desc.anchor[1] = 1.0f;
    desc.motor = true;
    desc.motor_speed = 1.0f;
    mge_joint axle = mge_joint2d_add(world, app, wheel, MGE_NULL_ENTITY, &desc);
    CHECK(axle != MGE_JOINT_INVALID, 35);

    mge_entity load = spawn(app, &box, 10.0f, 2.0f);
    mge_joint2d_desc_default(&desc, MGE_JOINT2D_WELD);
    desc.break_force = 5.0f;
    mge_joint weak = mge_joint2d_add(world, app, load, MGE_NULL_ENTITY, &desc);
    CHECK(mge_joint2d_add(world, app, load, load, &desc) == MGE_JOINT_INVALID, 36);
    desc.type = (mge_joint2d_type)42;
    CHECK(mge_joint2d_add(world, app, load, wheel, &desc) == MGE_JOINT_INVALID, 37);

    bool broke = false;
    for (i = 0; i < 60; ++i) {
        mge_joint broken = MGE_JOINT_INVALID;
        mge_physics2d_world_step(world, app, dt);
        broke = broke || (mge_physics2d_world_broken_joints(world, &broken, 1) == 1 && broken == weak);
    }
    CHECK(broke && !mge_joint2d_exists(world, weak), 38);
    mge_transform_get(app, hanging, &transform);
    CHECK(close_to(transform.position[1], 2.0f, 0.01f), 39);
    CHECK(close_to(mge_joint2d_angle(world, axle), 1.0f, 0.02f), 40);
    CHECK(mge_joint2d_set_motor(world, axle, true, -1.0f) == MGE_OK, 41);
    CHECK(mge_joint2d_set_motor(world, weak, true, -1.0f) == MGE_ERROR_NOT_FOUND, 42);
    mge_joint2d_remove(world, rod);
    CHECK(mge_physics2d_world_set_tiles(world, NULL, 0, 0, NULL) == MGE_OK, 43);
    for (i = 0; i < 60; ++i) mge_physics2d_world_step(world, app, dt);
    CHECK(close_to(mge_joint2d_angle(world, axle), 0.0f, 0.04f), 44);
    mge_transform_get(app, hanging, &transform);
    CHECK(transform.position[1] > 8.0f, 45); /* No rod and no ground */

    mge_physics2d_world_destroy(world);
    *result = 0;
    mge_app_request_stop(app);
    return true;
}

int test_c_physics2d(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 2;

    int testResult = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_physics2d;
    callbacks.user_data = &testResult;

    mge_app_run(&config, &callbacks);
    if (testResult != 0) printf("  check %d\n", testResult);
    TEST_ASSERT_EQ(testResult, 0);
    return 0;
}
