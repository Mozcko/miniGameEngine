#include "test_c.h"

/* Rigid bodies and joints on the engine's own solver (#507, #509) */

#define CHECK(cond, code)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            *result = (code);                                                                                \
            return false;                                                                                    \
        }                                                                                                    \
    } while (0)

static mge_block_id ground_generator(int32_t x, int32_t y, int32_t z, void* user_data) {
    (void)x;
    (void)z;
    (void)user_data;
    return y < 0 ? 1 : MGE_BLOCK_AIR;
}

static mge_entity spawn(mge_app* app, const mge_rigid_body_desc* desc, float x, float y, float z) {
    mge_transform transform = {{x, y, z}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};
    mge_entity entity = mge_entity_create(app);
    mge_transform_set(app, entity, &transform);
    mge_rigid_body_set_desc(app, entity, desc);
    return entity;
}

static bool on_init_physics(mge_app* app, void* user_data) {
    int* result = (int*)user_data;

    mge_rigid_body_desc box;
    mge_rigid_body_desc_default(&box, MGE_BODY_BOX);
    CHECK(box.struct_size == sizeof(box) && box.rotates && box.mass == 1.0f && box.radius == 0.5f, 1);

    /* Invalid calls */
    mge_entity empty = mge_entity_create(app);
    CHECK(mge_rigid_body_set_desc(app, empty, NULL) == MGE_ERROR_INVALID_ARGUMENT, 2);
    CHECK(mge_rigid_body_set_velocity(app, empty, NULL, NULL) == MGE_ERROR_NOT_FOUND, 3);
    mge_rigid_body_desc wrong = box;
    wrong.struct_size = 0;
    CHECK(mge_rigid_body_set_desc(app, empty, &wrong) == MGE_ERROR_INVALID_ARGUMENT, 4);
    wrong = box;
    wrong.shape = (mge_body_shape)99;
    CHECK(mge_rigid_body_set_desc(app, empty, &wrong) == MGE_ERROR_INVALID_ARGUMENT, 5);
    CHECK(mge_physics_world_step(NULL, app, NULL, 0.1f) == MGE_ERROR_INVALID_ARGUMENT, 6);
    CHECK(mge_collision_mesh_create(NULL, 0, NULL, 0) == NULL, 7);

    /* A caller built with an older, shorter struct gets defaults for the rest */
    wrong = box;
    wrong.struct_size = offsetof(mge_rigid_body_desc, mass);
    wrong.mass = 77.0f;
    CHECK(mge_rigid_body_set_desc(app, empty, &wrong) == MGE_OK, 8);
    mge_rigid_body_desc read;
    read.struct_size = sizeof(read);
    CHECK(mge_rigid_body_get_desc(app, empty, &read) == MGE_OK && read.mass == 1.0f && read.rotates, 9);
    mge_rigid_body_remove(app, empty);
    CHECK(mge_rigid_body_get_desc(app, empty, &read) == MGE_ERROR_NOT_FOUND, 10);

    /* Blocks at y < 0 for everything, and a mesh on top at x > 10 */
    mge_block_registry* blocks = mge_block_registry_create(app);
    mge_block_desc stone = {"stone", true, true, {1.0f, 1.0f, 1.0f, 1.0f}};
    mge_block_register(blocks, &stone);
    mge_voxel_world* voxels = mge_voxel_world_create(app, blocks, ground_generator, NULL);
    const float corners[12] = {10, 1, -9, 30, 1, -9, 30, 1, 9, 10, 1, 9};
    const uint32_t indices[6] = {0, 2, 1, 0, 3, 2};
    mge_collision_mesh* mesh = mge_collision_mesh_create(corners, 4, indices, 6);
    CHECK(mesh != NULL, 11);
    mge_rigid_body_desc table;
    mge_rigid_body_desc_default(&table, MGE_BODY_MESH);
    CHECK(table.mass == 0.0f, 12);
    table.mesh = mesh;
    spawn(app, &table, 0, 0, 0);
    mge_collision_mesh_destroy(mesh); /* The body keeps the triangles */

    mge_physics_world* physics = mge_physics_world_create(NULL);
    CHECK(mge_physics_world_set_substeps(physics, 0) == MGE_ERROR_INVALID_ARGUMENT, 13);
    CHECK(mge_physics_world_set_substeps(physics, 6) == MGE_OK, 14);

    mge_rigid_body_desc ball;
    mge_rigid_body_desc_default(&ball, MGE_BODY_SPHERE);
    ball.velocity[0] = 3.0f;
    mge_entity rolling = spawn(app, &ball, 0.0f, 0.5f, 0.0f);
    mge_entity on_mesh = spawn(app, &ball, 15.0f, 2.0f, 0.0f);
    box.half_extents[0] = 0.1f;
    box.half_extents[1] = 0.6f;
    mge_entity domino = spawn(app, &box, 0.0f, 0.6f, 5.0f);
    const float push[3] = {1.5f, 0.0f, 0.0f};
    const float top[3] = {0.0f, 1.1f, 5.0f};
    CHECK(mge_rigid_body_apply_impulse(app, domino, push, top) == MGE_OK, 15);
    CHECK(mge_rigid_body_get_desc(app, domino, &read) == MGE_OK, 16);
    CHECK(read.velocity[0] > 1.4f && read.angular_velocity[2] < -1.0f, 17);

    for (int i = 0; i < 90; ++i) {
        CHECK(mge_physics_world_step(physics, app, voxels, 1.0f / 60.0f) == MGE_OK, 18);
    }

    mge_transform transform;
    CHECK(mge_rigid_body_get_desc(app, rolling, &read) == MGE_OK && read.grounded, 19);
    CHECK(read.angular_velocity[2] < -3.0f && read.shape == MGE_BODY_SPHERE, 20);
    CHECK(mge_transform_get(app, rolling, &transform) == MGE_OK &&
              fabsf(transform.position[1] - 0.5f) < 0.02f,
          21);
    CHECK(mge_transform_get(app, on_mesh, &transform) == MGE_OK &&
              fabsf(transform.position[1] - 1.5f) < 0.02f,
          22);
    /* The domino lies on its side: a quarter turn around z */
    CHECK(mge_transform_get(app, domino, &transform) == MGE_OK && fabsf(transform.rotation[2]) > 0.69f, 23);
    CHECK(fabsf(transform.position[1] - 0.1f) < 0.02f, 24);

    const float still[3] = {0.0f, 0.0f, 0.0f};
    CHECK(mge_rigid_body_set_velocity(app, rolling, NULL, still) == MGE_OK, 25);
    CHECK(mge_rigid_body_get_desc(app, rolling, &read) == MGE_OK, 26);
    CHECK(read.velocity[0] > 1.0f && read.angular_velocity[2] == 0.0f, 27);

    /* The domino has been at rest for a while, and the rest comes to rest too */
    CHECK(mge_rigid_body_get_desc(app, domino, &read) == MGE_OK && read.can_sleep && read.sleeping, 28);
    CHECK(mge_physics_world_sleeping_count(physics) >= 1, 29);
    CHECK(mge_rigid_body_wake(app, domino) == MGE_OK, 30);
    CHECK(mge_physics_world_step(physics, app, voxels, 1.0f / 60.0f) == MGE_OK, 31);
    CHECK(mge_rigid_body_get_desc(app, domino, &read) == MGE_OK && !read.sleeping, 32);
    CHECK(mge_physics_world_set_sleep(physics, -1.0f, 0.5f) == MGE_ERROR_INVALID_ARGUMENT, 33);
    CHECK(mge_physics_world_set_sleep(physics, 0.0f, 0.5f) == MGE_OK, 34);
    for (int i = 0; i < 90; ++i) {
        mge_physics_world_step(physics, app, voxels, 1.0f / 60.0f);
    }
    CHECK(mge_physics_world_sleeping_count(physics) == 0, 35);
    CHECK(mge_rigid_body_wake(app, 0) != MGE_OK && mge_physics_world_sleeping_count(NULL) == 0, 36);

    /* Joints: a door that a motor opens, a weight on a chain that breaks, and a spring */
    mge_joint_desc hinge;
    mge_joint_desc_default(&hinge, MGE_JOINT_HINGE);
    CHECK(hinge.struct_size == sizeof(hinge) && hinge.max_limit > 3.0f && !hinge.motor, 40);
    hinge.anchor[0] = -20.0f;
    hinge.axis[1] = 1.0f;
    hinge.axis[2] = 0.0f;
    hinge.min_limit = 0.0f;
    hinge.max_limit = 1.5f;
    mge_rigid_body_desc_default(&box, MGE_BODY_BOX);
    mge_entity door = spawn(app, &box, -19.0f, 3.0f, 0.0f);
    mge_joint door_hinge = mge_joint_add(physics, app, door, MGE_NULL_ENTITY, &hinge);
    CHECK(door_hinge != MGE_JOINT_INVALID && mge_joint_exists(physics, door_hinge), 41);
    CHECK(mge_joint_set_motor(physics, door_hinge, true, 2.0f) == MGE_OK, 42);
    CHECK(mge_joint_set_motor(physics, 999, true, 2.0f) == MGE_ERROR_NOT_FOUND, 43);

    mge_rigid_body_desc heavy = ball;
    heavy.mass = 50.0f;
    heavy.velocity[0] = 0.0f;
    mge_entity link = spawn(app, &ball, 0.0f, 20.0f, -30.0f);
    mge_entity weight = spawn(app, &heavy, 0.0f, 18.0f, -30.0f);
    mge_joint_desc fixed;
    mge_joint_desc_default(&fixed, MGE_JOINT_FIXED);
    CHECK(mge_joint_add(physics, app, link, MGE_NULL_ENTITY, &fixed) != MGE_JOINT_INVALID, 44);
    fixed.break_force = 500.0f; /* 50 kg at 28 m/s^2 are 1400 N */
    mge_joint weld = mge_joint_add(physics, app, weight, link, &fixed);
    mge_joint_desc spring;
    mge_joint_desc_default(&spring, MGE_JOINT_DISTANCE);
    CHECK(spring.min_limit < 0.0f && spring.max_limit < 0.0f, 45);
    spring.anchor[1] = 20.0f;
    spring.anchor_b[1] = 22.0f;
    spring.frequency = 1.0f;
    spring.damping = 1.0f;
    mge_entity bob = spawn(app, &heavy, 0.0f, 20.0f, 0.0f);
    CHECK(mge_joint_add(physics, app, bob, MGE_NULL_ENTITY, &spring) != MGE_JOINT_INVALID, 46);

    mge_joint broken[2] = {0, 0};
    int steps = 0;
    while (mge_physics_world_broken_joints(physics, broken, 2) == 0) {
        CHECK(mge_physics_world_step(physics, app, NULL, 1.0f / 60.0f) == MGE_OK && ++steps < 30, 47);
    }
    CHECK(mge_physics_world_broken_joints(physics, broken, 2) == 1 && broken[0] == weld, 48);
    CHECK(!mge_joint_exists(physics, weld), 49);
    for (int i = 0; i < 120; ++i) {
        mge_physics_world_step(physics, app, NULL, 1.0f / 60.0f);
    }
    CHECK(mge_physics_world_broken_joints(physics, NULL, 0) == 0, 50);
    CHECK(fabsf(mge_joint_position(physics, door_hinge) - 1.5f) < 0.01f, 51);
    CHECK(mge_transform_get(app, door, &transform) == MGE_OK && transform.position[2] < -0.9f, 52);
    CHECK(mge_transform_get(app, weight, &transform) == MGE_OK && transform.position[1] < -20.0f, 53);
    CHECK(mge_transform_get(app, bob, &transform) == MGE_OK, 54);
    CHECK(fabsf(transform.position[1] - (20.0f - 28.0f / 39.478f)) < 0.05f, 55);

    /* Each type can be made; an unknown one, or without bodies, can't */
    for (int type = MGE_JOINT_FIXED; type <= MGE_JOINT_CONE; ++type) {
        mge_joint_desc any;
        mge_joint_desc_default(&any, (mge_joint_type)type);
        mge_joint made = mge_joint_add(physics, app, link, bob, &any);
        CHECK(made != MGE_JOINT_INVALID, 56);
        mge_joint_remove(physics, made);
        CHECK(!mge_joint_exists(physics, made), 57);
    }
    mge_joint_desc unknown;
    mge_joint_desc_default(&unknown, (mge_joint_type)99);
    CHECK(mge_joint_add(physics, app, link, bob, &unknown) == MGE_JOINT_INVALID, 58);
    CHECK(mge_joint_add(physics, app, empty, bob, &fixed) == MGE_JOINT_INVALID, 59);
    CHECK(mge_joint_add(physics, app, bob, bob, &fixed) == MGE_JOINT_INVALID, 60);
    CHECK(mge_joint_add(physics, app, bob, link, NULL) == MGE_JOINT_INVALID, 61);
    const float shift[3] = {100.0f, 0.0f, 0.0f};
    mge_physics_world_shift_origin(physics, shift);
    mge_physics_world_shift_origin(NULL, shift);

    mge_physics_world_destroy(physics);
    mge_voxel_world_destroy(voxels);
    mge_block_registry_destroy(blocks);
    mge_app_request_stop(app);
    *result = 0;
    return true;
}

int test_c_physics(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 2;

    int testResult = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_physics;
    callbacks.user_data = &testResult;

    mge_app_run(&config, &callbacks);
    if (testResult != 0) printf("  check %d\n", testResult);
    TEST_ASSERT_EQ(testResult, 0);
    return 0;
}
