#include "test_c.h"

/* Networking, large worlds and Jolt through the C API (#382) */

static int test_net_session(void) {
    mge_net_simulator* sim = mge_net_simulator_create(7);
    TEST_ASSERT(sim != NULL);
    mge_net_transport* serverPort = mge_net_simulator_endpoint(sim, 4000);
    mge_net_transport* clientPort = mge_net_simulator_endpoint(sim, 4001);
    TEST_ASSERT(serverPort != NULL && clientPort != NULL);
    TEST_ASSERT_EQ(mge_net_transport_port(serverPort), 4000);

    mge_net_conditions conditions = {20.0f, 0.0f, 0.0f, 0.0f};
    mge_net_simulator_set_conditions(sim, &conditions);

    mge_net_server* server = mge_net_server_create(serverPort, NULL);
    mge_net_client* client = mge_net_client_create(clientPort, NULL);
    TEST_ASSERT(server != NULL && client != NULL);
    TEST_ASSERT(mge_net_client_connect(client, "not an address", 0.0) == MGE_ERROR_INVALID_ARGUMENT);
    TEST_ASSERT(mge_net_client_connect(client, "127.0.0.1:4000", 0.0) == MGE_OK);
    TEST_ASSERT_EQ(mge_net_client_get_state(client), MGE_NET_CLIENT_CONNECTING);

    bool serverSawConnect = false, clientSawConnect = false, gotMessage = false;
    mge_net_client_id connected = MGE_NET_NO_CLIENT;
    int step;
    for (step = 0; step < 120 && !gotMessage; ++step) {
        const double now = mge_net_simulator_now(sim);
        mge_net_client_update(client, now);
        mge_net_server_update(server, now);
        mge_net_event e;
        while (mge_net_server_poll(server, &e)) {
            if (e.type == MGE_NET_CONNECTED) {
                serverSawConnect = true;
                connected = e.client;
                TEST_ASSERT(mge_net_server_send(server, e.client, MGE_NET_RELIABLE, "hello", 5));
            }
        }
        while (mge_net_client_poll(client, &e)) {
            if (e.type == MGE_NET_CONNECTED) clientSawConnect = true;
            if (e.type == MGE_NET_MESSAGE) {
                TEST_ASSERT_EQ(e.size, 5u);
                TEST_ASSERT(memcmp(e.data, "hello", 5) == 0);
                TEST_ASSERT_EQ(e.channel, MGE_NET_RELIABLE);
                gotMessage = true;
            }
        }
        mge_net_simulator_advance(sim, 1.0 / 60.0);
    }
    TEST_ASSERT(serverSawConnect && clientSawConnect && gotMessage);
    TEST_ASSERT_EQ(mge_net_server_client_count(server), 1u);
    TEST_ASSERT_EQ(mge_net_client_get_state(client), MGE_NET_CLIENT_CONNECTED);
    TEST_ASSERT_EQ(mge_net_client_get_id(client), connected);

    /* Kick: the client sees a disconnect */
    mge_net_server_kick(server, connected);
    bool kicked = false;
    for (step = 0; step < 120 && !kicked; ++step) {
        const double now = mge_net_simulator_now(sim);
        mge_net_server_update(server, now);
        mge_net_client_update(client, now);
        mge_net_event e;
        while (mge_net_server_poll(server, &e)) {}
        while (mge_net_client_poll(client, &e))
            if (e.type == MGE_NET_DISCONNECTED) kicked = true;
        mge_net_simulator_advance(sim, 1.0 / 60.0);
    }
    TEST_ASSERT(kicked);
    TEST_ASSERT_EQ(mge_net_server_client_count(server), 0u);

    mge_net_client_destroy(client);
    mge_net_server_destroy(server);
    mge_net_transport_destroy(clientPort);
    mge_net_transport_destroy(serverPort);
    mge_net_simulator_destroy(sim);
    return 0;
}

/* Replication: a server entity shows up in a client's registry (both in one app here, so the copy is a second
 * entity of the same world) */
typedef struct ReplicationState {
    int result;
} ReplicationState;

static bool on_init_replication(mge_app* app, void* user_data) {
    ReplicationState* state = (ReplicationState*)user_data;
    state->result = 1;
    mge_net_simulator* sim = mge_net_simulator_create(3);
    mge_net_transport* serverPort = mge_net_simulator_endpoint(sim, 5000);
    mge_net_transport* clientPort = mge_net_simulator_endpoint(sim, 5001);
    mge_net_server* server = mge_net_server_create(serverPort, NULL);
    mge_net_client* client = mge_net_client_create(clientPort, NULL);
    mge_replication_server* rs = mge_replication_server_create(app, server, NULL, 0);
    mge_replication_client* rc = mge_replication_client_create(app, client, NULL, 0);
    if (!rs || !rc) return false;

    const mge_entity crate = mge_entity_create(app);
    mge_transform t = {{3.0f, 4.0f, 5.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};
    mge_transform_set(app, crate, &t);
    if (mge_replication_server_replicate(rs, crate, MGE_NET_NO_CLIENT) != MGE_OK) return false;
    if (mge_replication_server_replicate(rs, MGE_NULL_ENTITY, MGE_NET_NO_CLIENT) == MGE_OK) return false;

    mge_net_client_connect(client, "127.0.0.1:5000", 0.0);
    int step;
    for (step = 0; step < 240 && mge_replication_client_entity_count(rc) == 0; ++step) {
        const double now = mge_net_simulator_now(sim);
        mge_replication_client_update(rc, now, 1.0f / 60.0f, NULL, 0);
        mge_replication_server_update(rs, now, 1.0f / 60.0f);
        mge_net_event e;
        while (mge_net_server_poll(server, &e)) {}
        while (mge_net_client_poll(client, &e)) {}
        mge_net_simulator_advance(sim, 1.0 / 60.0);
    }
    state->result = mge_replication_client_entity_count(rc) == 1 ? 0 : 2;
    if (mge_replication_client_owned_entity(rc) != MGE_NULL_ENTITY) state->result = 3;

    mge_replication_client_destroy(rc);
    mge_replication_server_destroy(rs);
    mge_net_client_destroy(client);
    mge_net_server_destroy(server);
    mge_net_transport_destroy(clientPort);
    mge_net_transport_destroy(serverPort);
    mge_net_simulator_destroy(sim);
    return true;
}

static int test_replication(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 1;
    ReplicationState state = {-1};
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_replication;
    callbacks.user_data = &state;
    mge_app_run(&config, &callbacks);
    if (state.result != 0) fprintf(stderr, "replication: result %d\n", state.result);
    TEST_ASSERT_EQ(state.result, 0);
    return 0;
}

static int test_floating_origin(void) {
    TEST_ASSERT(mge_floating_origin_create(0.0, 1.0) == NULL);
    mge_floating_origin* origin = mge_floating_origin_create(100.0, 10.0);
    TEST_ASSERT(origin != NULL);
    const float near[3] = {50.0f, 0.0f, 0.0f};
    float shift[3] = {0, 0, 0};
    TEST_ASSERT(!mge_floating_origin_update(origin, NULL, near, shift));
    const float far[3] = {1234.0f, 0.0f, -567.0f};
    TEST_ASSERT(mge_floating_origin_update(origin, NULL, far, shift));
    TEST_ASSERT_EQ(mge_floating_origin_rebase_count(origin), 1);
    double o[3];
    mge_floating_origin_get(origin, o);
    TEST_ASSERT(fabs(o[0] - 1230.0) < 1e-9 && fabs(o[2] + 570.0) < 1e-9);
    TEST_ASSERT(fabsf(shift[0] - 1230.0f) < 1e-3f);

    /* to_world(to_local(w)) == w */
    const double world[3] = {1e7 + 0.25, 2.0, -3.5};
    float local[3];
    double back[3];
    mge_floating_origin_to_local(origin, world, local);
    mge_floating_origin_to_world(origin, local, back);
    TEST_ASSERT(fabs(back[1] - 2.0) < 1e-6 && fabs(back[2] + 3.5) < 1e-6);
    mge_floating_origin_destroy(origin);
    return 0;
}

/* Cell streaming: cells along +x hold one crate each (cell 2 is empty, cell 3 is broken JSON) */
static int s_loads = 0;
static const char* load_cell(int32_t x, int32_t y, int32_t z, void* user_data) {
    (void)y;
    (void)z;
    (void)user_data;
    ++s_loads;
    if (x == 2) return NULL;
    if (x == 3) return "{ not json";
    return "{\"format\":\"mge-scene\",\"entities\":[{\"id\":1,\"components\":{\"Transform\":{\"position\":[5,"
           "0,5]}}}]}";
}

typedef struct CellsState {
    int result;
    mge_cell_streamer* streamer;
    mge_floating_origin* origin;
} CellsState;

static bool on_init_cells(mge_app* app, void* user_data) {
    CellsState* state = (CellsState*)user_data;
    int* result = &state->result;
    *result = 1;
    mge_floating_origin* origin = mge_floating_origin_create(1000.0, 10.0);
    mge_partition_settings settings;
    mge_partition_settings_default(&settings);
    if (settings.cell_size != 256.0) return false;
    settings.cell_size = 10.0;
    settings.load_radius = 15.0;
    settings.unload_radius = 25.0;
    settings.max_loads_per_update = 100;
    mge_cell_streamer* streamer = mge_cell_streamer_create(app, origin, &settings, load_cell, NULL);
    if (!streamer || mge_cell_streamer_create(app, origin, &settings, NULL, NULL) != NULL) return false;

    /* Focus in cell (0, 0): cells within 15 of it load (x and z from -2 to 1) */
    const float focus[3] = {5.0f, 0.0f, 5.0f};
    mge_cell_streamer_update(streamer, focus);
    if (mge_cell_streamer_resident_count(streamer) != 0 ||
        s_loads == 0) { /* Loaded, shown on the next update */
        *result = 5;
        return true;
    }
    mge_cell_streamer_update(streamer, focus);
    const uint32_t resident = mge_cell_streamer_resident_count(streamer);
    if (resident == 0 || s_loads == 0) {
        *result = 2;
        return true;
    }
    if (mge_cell_streamer_cell_entities(streamer, 0, 0, 0) != 1 ||
        mge_cell_streamer_entity_count(streamer) == 0 ||
        mge_cell_streamer_cell_entities(streamer, 50, 0, 50) != -1) {
        *result = 3;
        return true;
    }
    /* Moving far away unloads everything near the start */
    const float away[3] = {505.0f, 0.0f, 505.0f};
    mge_cell_streamer_update(streamer, away);
    if (mge_cell_streamer_cell_entities(streamer, 0, 0, 0) != -1) {
        *result = 4;
        return true;
    }
    /* Flush: everything around the focus at once */
    mge_cell_streamer_flush(streamer, away);
    if (mge_cell_streamer_cell_entities(streamer, 50, 0, 50) != 1) {
        *result = 6;
        return true;
    }
    /* Left alive on purpose: the app's shutdown makes it inert, destroying it afterwards is still safe */
    state->streamer = streamer;
    state->origin = origin;
    *result = 0;
    return true;
}

static int test_cells(void) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.headless = true;
    config.max_frames = 1;
    CellsState state;
    memset(&state, 0, sizeof(state));
    state.result = -1;
    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init_cells;
    callbacks.user_data = &state;
    mge_app_run(&config, &callbacks);
    if (state.result != 0) fprintf(stderr, "cells: result %d\n", state.result);
    TEST_ASSERT_EQ(state.result, 0);
    TEST_ASSERT_EQ(mge_cell_streamer_resident_count(state.streamer), 0u); /* Inert after the app */
    mge_cell_streamer_destroy(state.streamer);
    mge_floating_origin_destroy(state.origin);
    return 0;
}

static int test_jolt(void) {
    if (!mge_jolt_available()) {
        TEST_ASSERT(mge_jolt_world_create(NULL) == NULL);
        TEST_ASSERT(mge_jolt_body_get_velocity(NULL, 0, NULL) == MGE_ERROR_UNSUPPORTED);
        printf("  (Jolt not built: only the stubs were checked)\n");
        return 0;
    }
    mge_jolt_world* world = mge_jolt_world_create(NULL);
    TEST_ASSERT(world != NULL);
    mge_jolt_body_desc ground;
    mge_jolt_body_desc_default(&ground);
    ground.motion = MGE_JOLT_STATIC;
    ground.half_extents[0] = ground.half_extents[2] = 20.0f;
    ground.half_extents[1] = 0.5f;
    const float groundPos[3] = {0.0f, -0.5f, 0.0f};
    const mge_jolt_body floor = mge_jolt_body_add(world, &ground, groundPos, NULL);
    TEST_ASSERT(floor != MGE_JOLT_INVALID);

    mge_jolt_body_desc ball;
    mge_jolt_body_desc_default(&ball);
    ball.shape = MGE_JOLT_SPHERE;
    ball.radius = 0.5f;
    const float ballPos[3] = {0.0f, 5.0f, 0.0f};
    const mge_jolt_body sphere = mge_jolt_body_add(world, &ball, ballPos, NULL);
    TEST_ASSERT(sphere != MGE_JOLT_INVALID);
    TEST_ASSERT_EQ(mge_jolt_world_body_count(world), 2u);

    int i;
    for (i = 0; i < 180; ++i) mge_jolt_world_step(world, 1.0f / 60.0f);
    float p[3], q[4];
    TEST_ASSERT(mge_jolt_body_get_transform(world, sphere, p, q) == MGE_OK);
    TEST_ASSERT(fabsf(p[1] - 0.5f) < 0.1f); /* Resting on the floor */

    /* Ray down hits the sphere's top */
    const float origin[3] = {0.0f, 10.0f, 0.0f};
    const float down[3] = {0.0f, -1.0f, 0.0f};
    mge_jolt_ray_hit hit;
    TEST_ASSERT(mge_jolt_raycast(world, origin, down, 100.0f, &hit));
    TEST_ASSERT_EQ(hit.body, sphere);
    TEST_ASSERT(fabsf(hit.point[1] - 1.0f) < 0.1f);

    /* A breakable hinge to the world */
    mge_jolt_joint_desc hinge;
    mge_jolt_joint_desc_default(&hinge, MGE_JOLT_JOINT_HINGE);
    hinge.anchor[1] = 0.5f;
    hinge.break_force = 1.0f;
    const mge_jolt_joint joint = mge_jolt_joint_add(world, sphere, MGE_JOLT_INVALID, &hinge);
    TEST_ASSERT(joint != MGE_JOLT_INVALID);
    const float kick[3] = {0.0f, 500.0f, 0.0f};
    TEST_ASSERT(mge_jolt_body_add_impulse(world, sphere, kick) == MGE_OK);
    for (i = 0; i < 10; ++i) mge_jolt_world_step(world, 1.0f / 60.0f);
    TEST_ASSERT(mge_jolt_joint_is_broken(world, joint));

    mge_jolt_body_remove(world, sphere);
    TEST_ASSERT(mge_jolt_body_get_transform(world, sphere, p, q) == MGE_ERROR_INVALID_HANDLE);
    mge_jolt_world_destroy(world);
    return 0;
}

int test_c_worlds(void) {
    TEST_ASSERT_EQ(test_net_session(), 0);
    TEST_ASSERT_EQ(test_replication(), 0);
    TEST_ASSERT_EQ(test_floating_origin(), 0);
    TEST_ASSERT_EQ(test_cells(), 0);
    TEST_ASSERT_EQ(test_jolt(), 0);
    return 0;
}
