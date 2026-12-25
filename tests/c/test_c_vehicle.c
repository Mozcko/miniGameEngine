#include "test_c.h"

/* Forces, raycasts, vehicles and the chase camera (#511) */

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

static bool check_chase_camera(mge_app* app, int* result) {
    mge_chase_config config;
    mge_chase_config_default(&config);
    CHECK(config.struct_size == sizeof(config) && config.distance == 6.0f && config.fov == 60.0f, 60);
    config.distance = 8.0f;
    mge_chase_camera* camera = mge_chase_camera_create(&config);
    CHECK(camera != NULL, 61);
    config.struct_size = 0;
    CHECK(mge_chase_camera_create(&config) == NULL, 62);

    const float position[3] = {1.0f, 0.0f, 2.0f};
    const float ahead[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float fast[3] = {0.0f, 0.0f, -40.0f};
    float eye[3];
    mge_chase_camera_snap(camera, position, ahead);
    mge_chase_camera_position(camera, eye);
    CHECK(fabsf(eye[0] - 1.0f) < 1e-4f && fabsf(eye[1] - 2.2f) < 1e-4f && fabsf(eye[2] - 10.0f) < 1e-4f, 63);
    CHECK(fabsf(mge_chase_camera_fov(camera) - 60.0f) < 1e-4f, 64);
    for (int i = 0; i < 300; ++i) {
        mge_chase_camera_update(camera, 1.0f / 60.0f, position, ahead, fast);
    }
    CHECK(fabsf(mge_chase_camera_fov(camera) - 72.0f) < 0.1f, 65);
    mge_chase_camera_position(camera, eye);
    CHECK(fabsf(eye[2] - 11.0f) < 0.02f, 66);
    float view[16];
    mge_chase_camera_view(camera, view);
    /* The camera is at the origin of its own view */
    CHECK(fabsf(view[0] * eye[0] + view[4] * eye[1] + view[8] * eye[2] + view[12]) < 1e-3f, 67);

    mge_entity eyes = mge_entity_create(app);
    mge_transform transform;
    mge_chase_camera_apply(camera, app, eyes);
    CHECK(mge_transform_get(app, eyes, &transform) == MGE_OK && transform.position[2] == eye[2], 68);
    mge_chase_camera_set_look_back(camera, true);
    mge_chase_camera_snap(camera, position, ahead);
    mge_chase_camera_position(camera, eye);
    CHECK(eye[2] < 0.0f, 69);

    mge_chase_camera_update(camera, 0.1f, NULL, ahead, NULL);
    mge_chase_camera_update(NULL, 0.1f, position, ahead, NULL);
    mge_chase_camera_view(NULL, view);
    mge_chase_camera_destroy(camera);
    mge_chase_camera_destroy(NULL);
    return true;
}

static bool on_init_vehicle(mge_app* app, void* user_data) {
    int* result = (int*)user_data;
    const float dt = 1.0f / 60.0f;

    mge_block_registry* blocks = mge_block_registry_create(app);
    mge_block_desc stone = {"stone", true, true, {1.0f, 1.0f, 1.0f, 1.0f}};
    mge_block_register(blocks, &stone);
    mge_voxel_world* voxels = mge_voxel_world_create(app, blocks, ground_generator, NULL);
    mge_physics_world* physics = mge_physics_world_create(NULL);

    /* A force as strong as gravity holds a body; without it, it falls */
    mge_rigid_body_desc box;
    mge_rigid_body_desc_default(&box, MGE_BODY_BOX);
    box.mass = 2.0f;
    mge_entity held = spawn(app, &box, 20.0f, 10.0f, 0.0f);
    mge_entity spun = spawn(app, &box, 30.0f, 10.0f, 0.0f);
    const float up[3] = {0.0f, 56.0f, 0.0f};
    const float beside[3] = {31.0f, 10.0f, 0.0f};
    for (int i = 0; i < 30; ++i) {
        CHECK(mge_rigid_body_add_force(app, held, up, NULL) == MGE_OK, 1);
        if (i < 5) {
            CHECK(mge_rigid_body_add_force(app, spun, up, beside) == MGE_OK, 2);
        }
        CHECK(mge_physics_world_step(physics, app, voxels, dt) == MGE_OK, 3);
    }
    mge_transform transform;
    CHECK(mge_transform_get(app, held, &transform) == MGE_OK && fabsf(transform.position[1] - 10.0f) < 0.01f,
          4);
    mge_rigid_body_desc read;
    read.struct_size = sizeof(read);
    CHECK(mge_rigid_body_get_desc(app, spun, &read) == MGE_OK && read.angular_velocity[2] > 1.0f, 5);
    CHECK(mge_rigid_body_add_force(app, held, NULL, NULL) == MGE_ERROR_INVALID_ARGUMENT, 6);
    CHECK(mge_rigid_body_add_force(app, MGE_NULL_ENTITY, up, NULL) == MGE_ERROR_NOT_FOUND, 7);

    /* Rays: a body, the ground behind it, and nothing */
    const float above[3] = {20.0f, 15.0f, 0.0f};
    const float down[3] = {0.0f, -2.0f, 0.0f};
    mge_body_raycast_hit hit;
    CHECK(mge_physics_world_raycast(physics, app, voxels, above, down, 50.0f, MGE_NULL_ENTITY, &hit), 10);
    CHECK(hit.entity == held && fabsf(hit.distance - 4.5f) < 0.02f && hit.normal[1] > 0.99f, 11);
    CHECK(mge_physics_world_raycast(physics, app, voxels, above, down, 50.0f, held, &hit), 12);
    CHECK(hit.entity == MGE_NULL_ENTITY && fabsf(hit.distance - 15.0f) < 1e-3f, 13);
    CHECK(fabsf(hit.point[1]) < 1e-3f && fabsf(hit.point[0] - 20.0f) < 1e-3f, 14);
    CHECK(!mge_physics_world_raycast(physics, app, NULL, above, down, 50.0f, held, NULL), 15);
    CHECK(!mge_physics_world_raycast(physics, app, voxels, above, down, 3.0f, held, NULL), 16);
    const float nowhere[3] = {0.0f, 0.0f, 0.0f};
    CHECK(!mge_physics_world_raycast(physics, app, voxels, above, nowhere, 50.0f, held, NULL), 17);

    /* A car */
    mge_vehicle_desc desc;
    mge_vehicle_desc_default(&desc);
    CHECK(desc.struct_size == sizeof(desc) && desc.top_speed > 0.0f && desc.anti_lock, 20);
    desc.top_speed = 20.0f;
    mge_vehicle_wheel wheels[4];
    mge_vehicle_car_wheels(1.6f, 2.6f, -0.1f, 0.35f, MGE_DRIVE_FRONT, wheels);
    CHECK(wheels[0].driven && !wheels[2].driven && wheels[2].handbrake && wheels[1].steering == 1.0f, 21);
    CHECK(wheels[0].attach[0] == -0.8f && wheels[0].attach[2] == -1.3f && wheels[3].radius == 0.35f, 22);
    mge_vehicle_wheel wheel;
    mge_vehicle_wheel_default(&wheel);
    CHECK(wheel.struct_size == sizeof(wheel) && wheel.grip > 1.0f, 23);

    mge_rigid_body_desc_default(&box, MGE_BODY_BOX);
    box.half_extents[0] = 0.9f;
    box.half_extents[1] = 0.35f;
    box.half_extents[2] = 2.0f;
    box.mass = 1200.0f;
    mge_entity car = spawn(app, &box, 0.0f, 0.8f, 0.0f);
    CHECK(!mge_vehicle_has(app, car), 24);
    CHECK(mge_vehicle_set(app, car, &desc, NULL, 0) == MGE_ERROR_NOT_FOUND, 25);
    CHECK(mge_vehicle_set_input(app, car, 1.0f, 0.0f, 0.0f, 0.0f) == MGE_ERROR_NOT_FOUND, 26);
    wheels[3].struct_size = 0;
    CHECK(mge_vehicle_set(app, car, &desc, wheels, 4) == MGE_ERROR_INVALID_ARGUMENT, 27);
    wheels[3].struct_size = sizeof(wheels[3]);
    CHECK(mge_vehicle_set(app, car, &desc, wheels, 4) == MGE_OK && mge_vehicle_has(app, car), 28);
    CHECK(mge_vehicle_set_input(app, car, 1.0f, 0.0f, 0.0f, 0.0f) == MGE_OK, 29);
    for (int i = 0; i < 300; ++i) {
        mge_physics_world_step(physics, app, voxels, dt);
    }
    mge_vehicle_state state;
    state.struct_size = sizeof(state);
    CHECK(mge_vehicle_get_state(app, car, &state) == MGE_OK, 30);
    CHECK(state.speed > 17.0f && state.speed < 20.5f, 31);
    CHECK(state.wheel_count == 4 && state.grounded_wheels == 4, 32);
    CHECK(mge_transform_get(app, car, &transform) == MGE_OK && transform.position[2] < -40.0f, 33);
    CHECK(fabsf(transform.position[0]) < 0.1f, 34);
    mge_vehicle_wheel_state front;
    front.struct_size = sizeof(front);
    CHECK(mge_vehicle_get_wheel(app, car, 1, &front) == MGE_OK, 35);
    CHECK(front.grounded && front.ground == MGE_NULL_ENTITY && front.contact_normal[1] > 0.99f, 36);
    CHECK(fabsf(front.position[1] - 0.35f) < 0.03f && front.position[0] > transform.position[0] + 0.7f, 37);
    CHECK(fabsf(front.spin * 0.35f - state.speed) < 1.0f && front.load > 1000.0f, 38);
    CHECK(mge_vehicle_get_wheel(app, car, 4, &front) == MGE_ERROR_INVALID_ARGUMENT, 39);

    /* Other settings keep the wheels as they are, and on ice it can hardly turn or brake */
    desc.max_steer = 0.5f;
    CHECK(mge_vehicle_set(app, car, &desc, NULL, 0) == MGE_OK, 40);
    CHECK(mge_vehicle_get_state(app, car, &state) == MGE_OK && state.grounded_wheels == 4, 41);
    CHECK(mge_vehicle_set_grip(app, car, 4, 0.1f) == MGE_ERROR_INVALID_ARGUMENT, 42);
    CHECK(mge_vehicle_set_grip(app, car, -1, 0.05f) == MGE_OK, 43);
    CHECK(mge_vehicle_set_input(app, car, 0.0f, 1.0f, 1.0f, 0.0f) == MGE_OK, 44);
    for (int i = 0; i < 60; ++i) {
        mge_physics_world_step(physics, app, voxels, dt);
    }
    CHECK(mge_vehicle_get_state(app, car, &state) == MGE_OK && state.speed > 15.0f, 45);
    CHECK(mge_vehicle_set_grip(app, car, -1, 1.2f) == MGE_OK, 46);
    for (int i = 0; i < 120; ++i) {
        mge_physics_world_step(physics, app, voxels, dt);
    }
    CHECK(mge_vehicle_get_state(app, car, &state) == MGE_OK && fabsf(state.speed) < 0.1f, 47);
    CHECK(mge_vehicle_get_wheel(app, car, 0, &front) == MGE_OK && fabsf(front.steer_angle - 0.5f) < 0.2f, 48);

    mge_vehicle_remove(app, car);
    CHECK(!mge_vehicle_has(app, car), 49);
    CHECK(mge_vehicle_get_state(app, car, &state) == MGE_ERROR_NOT_FOUND, 50);
    mge_vehicle_remove(app, car);

    if (!check_chase_camera(app, result)) return false;

    mge_physics_world_destroy(physics);
    mge_voxel_world_destroy(voxels);
    mge_block_registry_destroy(blocks);
    mge_app_request_stop(app);
    *result = 0;
    return true;
}

int test_c_vehicle(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 2;

    int testResult = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_vehicle;
    callbacks.user_data = &testResult;

    mge_app_run(&config, &callbacks);
    if (testResult != 0) printf("  check %d\n", testResult);
    TEST_ASSERT_EQ(testResult, 0);
    return 0;
}
