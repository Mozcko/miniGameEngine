/* Ways through points, and cameras in somebody's hands (#547): no app needed */
#include "test_c.h"

#include <mge/c/mge_c.h>

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                  \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)

static int is_at(const float p[3], float x, float y, float z, float by) {
    return fabsf(p[0] - x) < by && fabsf(p[1] - y) < by && fabsf(p[2] - z) < by;
}

int test_c_camera_motion(void) {
    const float corners[] = {0, 0, 0, 4, 0, 0, 4, 0, 4, 0, 0, 4};
    mge_spline* open = mge_spline_create(corners, 4, false);
    mge_spline* closed = mge_spline_create(corners, 4, true);
    float p[3], way[3];
    CHECK(open && closed);
    CHECK(mge_spline_length(open) > 12.0f);
    CHECK(mge_spline_length(closed) > mge_spline_length(open));
    mge_spline_at(open, -3.0f, p);
    CHECK(is_at(p, 0, 0, 0, 1e-4f));
    mge_spline_at(open, 1000.0f, p);
    CHECK(is_at(p, 0, 0, 4, 1e-3f));
    mge_spline_at(closed, mge_spline_length(closed), p);
    CHECK(is_at(p, 0, 0, 0, 1e-2f));
    mge_spline_direction(open, mge_spline_length(open) * 0.5f, way);
    CHECK(is_at(way, 0, 0, 1, 0.05f));
    {
        const float corner[3] = {4, 0, 0};
        mge_spline_at(open, mge_spline_nearest(open, corner), p);
        CHECK(is_at(p, 4, 0, 0, 1e-2f));
    }
    mge_spline_at(open, NAN, p);
    CHECK(is_at(p, 0, 0, 0, 1e-4f));
    mge_spline_destroy(open);
    mge_spline_destroy(closed);

    CHECK(mge_spline_create(corners, 1, false) == NULL);
    CHECK(mge_spline_create(NULL, 3, false) == NULL);
    CHECK(strstr(mge_last_error(), "two points") != NULL);
    mge_spline_destroy(NULL);
    CHECK(mge_spline_length(NULL) == 0.0f);
    mge_spline_at(NULL, 1.0f, p);
    CHECK(is_at(p, 0, 0, 0, 1e-6f));

    {
        mge_camera_noise noise;
        float a[3] = {1, 2, 3}, turned[4] = {0, 0, 0, 1};
        float b[3] = {1, 2, 3}, again[4] = {0, 0, 0, 1};
        mge_camera_noise_handheld(1.0f, 7, &noise);
        CHECK(noise.degrees > 0.0f && noise.metres > 0.0f && noise.hertz > 0.0f && noise.seed == 7);
        CHECK(mge_camera_noise_apply(&noise, 2.3f, a, turned) == MGE_OK);
        CHECK(mge_camera_noise_apply(&noise, 2.3f, b, again) == MGE_OK);
        CHECK(memcmp(a, b, sizeof a) == 0 && memcmp(turned, again, sizeof turned) == 0);
        CHECK(!is_at(a, 1, 2, 3, 1e-6f));
        CHECK(is_at(a, 1, 2, 3, 0.05f));
        CHECK(turned[3] > 0.99f && turned[3] < 1.0f);
        CHECK(mge_camera_noise_apply(NULL, 0.0f, a, turned) == MGE_ERROR_INVALID_ARGUMENT);
        CHECK(mge_camera_noise_apply(&noise, NAN, a, turned) == MGE_ERROR_INVALID_ARGUMENT);
        CHECK(mge_camera_noise_apply(&noise, 0.0f, NULL, turned) == MGE_ERROR_INVALID_ARGUMENT);
    }
    {
        float a[3] = {0, 0, 0}, turned[4] = {0, 0, 0, 1};
        CHECK(mge_camera_shake_apply(1.0f, 0.6f, 0.6f, 1, a, turned) == MGE_OK);
        CHECK(is_at(a, 0, 0, 0, 1e-9f)); /* It's over */
        CHECK(mge_camera_shake_apply(1.0f, 0.03f, 0.6f, 1, a, turned) == MGE_OK);
        CHECK(!is_at(a, 0, 0, 0, 1e-4f));
        CHECK(mge_camera_shake_apply(1.0f, 0.03f, INFINITY, 1, a, turned) == MGE_ERROR_INVALID_ARGUMENT);
        CHECK(mge_camera_shake_apply(1.0f, 0.03f, 0.6f, 1, a, NULL) == MGE_ERROR_INVALID_ARGUMENT);
    }
    return 0;
}
