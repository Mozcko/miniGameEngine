#include "test_c.h"

/* Rigid bodies on the engine's own solver (#507) */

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
