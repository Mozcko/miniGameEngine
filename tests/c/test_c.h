#ifndef TEST_C_H
#define TEST_C_H

#include <mge/c/mge_c.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_ASSERT(cond)                                                                                    \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            fprintf(stderr, "FAIL at %s:%d: %s\n", __FILE__, __LINE__, #cond);                               \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)

#define TEST_ASSERT_EQ(a, b)                                                                                 \
    do {                                                                                                     \
        if ((a) != (b)) {                                                                                    \
            fprintf(stderr, "FAIL at %s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b);                        \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)

#define TEST_ASSERT_STR_EQ(a, b)                                                                             \
    do {                                                                                                     \
        if (strcmp((a), (b)) != 0) {                                                                         \
            fprintf(stderr, "FAIL at %s:%d: '%s' != '%s'\n", __FILE__, __LINE__, (a), (b));                  \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)

int test_c_lifecycle(void);
int test_c_ecs(void);
int test_c_scene(void);
int test_c_input(void);
int test_c_gamepad(void);
int test_c_audio(void);
int test_c_fx(void);
int test_c_fx_gpu(void);
int test_c_voxel(void);
int test_c_model(void);
int test_c_acting(void);
int test_c_staging(void);
int test_c_camera_motion(void);
const char* test_c_skinned_gltf(void); /* Of test_c_model.c: a joint "Bone", clips "Spin" and "Idle" */
int test_c_render(void);
int test_c_motion_gpu(void);
int test_c_views(void);
int test_c_views_gpu(void);
int test_c_lights_gpu(void);
int test_c_water(void);
int test_c_crash_reports(void);
int test_c_replays(void);
int test_c_touch(void);
int test_c_accessibility(void);
int test_c_fonts(void);
int test_c_video(void);
int test_c_rigs(void);
int test_c_services(void);
int test_c_rigs_gpu(void);
int test_c_water_gpu(void);
int test_c_fog(void);
int test_c_fog_gpu(void);
int test_c_lights2d(void);
int test_c_lights2d_gpu(void);
int test_c_decals(void);
int test_c_decals_gpu(void);
int test_c_terrain(void);
int test_c_terrain_gpu(void);

/* read_png.cpp */
uint8_t* testReadPng(const char* path, int* width, int* height);
int test_c_safety(void);
int test_c_nav(void);
int test_c_physics(void);
int test_c_physics2d(void);
int test_c_vehicle(void);
int test_c_soft_body(void);
int test_c_abilities(void);
int test_c_items(void);
int test_c_quests(void);
int test_c_strategy(void);
int test_c_attributes(void);
int test_c_ui(void);
int test_c_worlds(void);

#endif /* TEST_C_H */
