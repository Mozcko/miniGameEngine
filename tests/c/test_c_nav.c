#include "test_c.h"

/* A 10 × 10 floor with a wall from x = 4 to 6, open only at the back (z 8..10): a 4 × 3 vertex grid
 * (x 0, 4, 6, 10; z 0, 8, 10) with every cell but the wall's front one */
static int test_navmesh(void) {
    const float xs[4] = {0, 4, 6, 10};
    const float zs[3] = {0, 8, 10};
    float positions[12 * 3];
    int vx, vz;
    for (vz = 0; vz < 3; ++vz)
        for (vx = 0; vx < 4; ++vx) {
            float* p = positions + (vz * 4 + vx) * 3;
            p[0] = xs[vx];
            p[1] = 0.0f;
            p[2] = zs[vz];
        }
    /* Cells (x, z): (0,0) (0,1) (1,1) (2,0) (2,1); each as two triangles, CCW seen from above (+Y) */
    const int cells[5][2] = {{0, 0}, {0, 1}, {1, 1}, {2, 0}, {2, 1}};
    uint32_t indices[5 * 6];
    int c;
    for (c = 0; c < 5; ++c) {
        const uint32_t a = (uint32_t)(cells[c][1] * 4 + cells[c][0]), b = a + 1, d = a + 4, e = a + 5;
        uint32_t* t = indices + c * 6;
        t[0] = a;
        t[1] = d;
        t[2] = e;
        t[3] = a;
        t[4] = e;
        t[5] = b;
    }
    mge_navmesh* mesh = mge_navmesh_build(positions, 12, indices, 30, 0.0f);
    TEST_ASSERT(mesh != NULL);
    TEST_ASSERT_EQ(mge_navmesh_triangle_count(mesh), 10);
    TEST_ASSERT_EQ(mge_navmesh_region_count(mesh), 1);

    const float start[3] = {1.0f, 0.0f, 1.0f};
    const float end[3] = {9.0f, 0.0f, 1.0f};
    float points[3 * 16];
    int32_t links[16];
    const int32_t count = mge_navmesh_find_path(mesh, start, end, NULL, points, links, 16);
    TEST_ASSERT(count >= 3); /* Has to go around through the gap */
    TEST_ASSERT(fabsf(points[0] - 1.0f) < 1e-3f && fabsf(points[2] - 1.0f) < 1e-3f);
    TEST_ASSERT(fabsf(points[(count - 1) * 3] - 9.0f) < 1e-3f);
    int32_t i;
    int reaches_gap = 0;
    for (i = 0; i < count; ++i) {
        TEST_ASSERT_EQ(links[i], -1);
        if (points[i * 3 + 2] >= 8.0f - 1e-3f) reaches_gap = 1;
    }
    TEST_ASSERT(reaches_gap);

    /* Capacity smaller than the path: the total is still returned */
    TEST_ASSERT_EQ(mge_navmesh_find_path(mesh, start, end, NULL, points, NULL, 1), count);

    /* Options: snapping too short → no path */
    mge_nav_query_options options;
    mge_nav_query_options_default(&options);
    TEST_ASSERT(options.struct_size == sizeof(options) && options.shortcut);
    options.max_snap_distance = 0.1f;
    const float off_mesh[3] = {1.0f, 3.0f, 1.0f};
    TEST_ASSERT_EQ(mge_navmesh_find_path(mesh, off_mesh, end, &options, points, NULL, 16), 0);
    options.struct_size = 0;
    TEST_ASSERT_EQ(mge_navmesh_find_path(mesh, start, end, &options, points, NULL, 16), -1);

    /* The wall blocks the straight line; along the left floor it is clear */
    float fraction = 0.0f;
    TEST_ASSERT(mge_navmesh_raycast(mesh, start, end, 0.5f, &fraction, NULL));
    TEST_ASSERT(fraction > 0.3f && fraction < 0.5f);
    const float along[3] = {3.0f, 0.0f, 9.0f};
    TEST_ASSERT(!mge_navmesh_raycast(mesh, start, along, 0.5f, &fraction, NULL));

    float nearest[3];
    const float above[3] = {5.0f, 1.0f, 2.0f};
    TEST_ASSERT(mge_navmesh_find_nearest(mesh, above, 2.0f, nearest));
    TEST_ASSERT(fabsf(nearest[1]) < 1e-3f);
    TEST_ASSERT(!mge_navmesh_find_nearest(mesh, above, 0.5f, nearest));

    /* An off-mesh link over the wall makes the path take it */
    const float jump_from[3] = {3.5f, 0.0f, 1.0f};
    const float jump_to[3] = {6.5f, 0.0f, 1.0f};
    const int32_t link = mge_navmesh_add_link(mesh, jump_from, jump_to, true, -1.0f, 7, 1.0f);
    TEST_ASSERT_EQ(link, 0);
    const int32_t linked = mge_navmesh_find_path(mesh, start, end, NULL, points, links, 16);
    TEST_ASSERT(linked > 0);
    int took_link = 0;
    for (i = 0; i < linked; ++i)
        if (links[i] == link) took_link = 1;
    TEST_ASSERT(took_link);

    mge_navmesh_destroy(mesh);
    TEST_ASSERT(mge_navmesh_build(NULL, 0, NULL, 0, 0.0f) == NULL);
    mge_navmesh_destroy(NULL);
    return 0;
}

static int test_grid(void) {
    /* 5 × 5, wall in column 2 except row 4 */
    float costs[25];
    int i;
    for (i = 0; i < 25; ++i) costs[i] = 1.0f;
    for (i = 0; i < 4; ++i) costs[i * 5 + 2] = 0.0f;

    int32_t cells[2 * 32];
    mge_grid_path_options options;
    mge_grid_path_options_default(&options);
    options.allow_diagonal = false;
    const int32_t count = mge_grid_find_path(5, 5, costs, 0, 0, 4, 0, &options, cells, 32);
    TEST_ASSERT_EQ(count, 13); /* Down 4, across 4, up 4, plus the start */
    TEST_ASSERT_EQ(cells[0], 0);
    TEST_ASSERT_EQ(cells[1], 0);
    TEST_ASSERT_EQ(cells[(count - 1) * 2], 4);
    TEST_ASSERT_EQ(cells[(count - 1) * 2 + 1], 0);
    for (i = 0; i < count; ++i) TEST_ASSERT(costs[cells[i * 2 + 1] * 5 + cells[i * 2]] > 0.0f);
    /* As if every free cell cost 1 */
    options.uniform_cost = true;
    TEST_ASSERT_EQ(mge_grid_find_path(5, 5, costs, 0, 0, 4, 0, &options, cells, 32), count);
    TEST_ASSERT_EQ(cells[(count - 1) * 2], 4);
    options.uniform_cost = false;
    TEST_ASSERT_EQ(mge_grid_find_path(5, 5, costs, 0, 0, 2, 0, NULL, cells, 32), 0); /* Goal blocked */
    TEST_ASSERT_EQ(mge_grid_find_path(0, 5, costs, 0, 0, 4, 0, NULL, cells, 32), -1);

    const int32_t goal[2] = {4, 0};
    mge_flow_field* field = mge_flow_field_build(5, 5, costs, goal, 1, &options);
    TEST_ASSERT(field != NULL);
    TEST_ASSERT(fabsf(mge_flow_field_distance(field, 4, 0)) < 1e-6f);
    TEST_ASSERT(fabsf(mge_flow_field_distance(field, 0, 0) - 12.0f) < 1e-4f);
    TEST_ASSERT(isinf(mge_flow_field_distance(field, 2, 0)));
    int32_t nx = -1, ny = -1;
    TEST_ASSERT(mge_flow_field_next(field, 0, 0, &nx, &ny));
    TEST_ASSERT((nx == 1 && ny == 0) || (nx == 0 && ny == 1)); /* One step, one cost closer */
    TEST_ASSERT(fabsf(mge_flow_field_distance(field, nx, ny) - 11.0f) < 1e-4f);
    TEST_ASSERT(!mge_flow_field_next(field, 4, 0, &nx, &ny));
    float dx = 0.0f, dy = 0.0f;
    mge_flow_field_direction(field, 1, 1, &dx, &dy); /* Beside the wall: only down leads to the gap */
    TEST_ASSERT(fabsf(dx) < 1e-6f && fabsf(dy - 1.0f) < 1e-6f);
    mge_flow_field_sample(field, 1.5f, 1.5f, &dx, &dy);
    TEST_ASSERT(dy > 0.5f && fabsf(dx * dx + dy * dy - 1.0f) < 1e-4f);
    mge_flow_field_destroy(field);

    const int32_t blocked_goal[2] = {2, 0};
    TEST_ASSERT(mge_flow_field_build(5, 5, costs, blocked_goal, 1, NULL) == NULL);
    TEST_ASSERT(strlen(mge_last_error()) > 0);
    return 0;
}

int test_c_nav(void) {
    if (test_navmesh() != 0) return 1;
    if (test_grid() != 0) return 1;
    return 0;
}
