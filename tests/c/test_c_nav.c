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

static int test_grid_hierarchy(void) {
    /* 64 × 64, a wall in column 32 except the last row */
    static float costs[64 * 64];
    static int32_t cells[2 * 512];
    int i;
    for (i = 0; i < 64 * 64; ++i) costs[i] = 1.0f;
    for (i = 0; i < 63; ++i) costs[i * 64 + 32] = 0.0f;
    mge_grid_hierarchy_options options;
    mge_grid_hierarchy_options_default(&options);
    TEST_ASSERT_EQ(options.chunk_size, 32);
    TEST_ASSERT(options.allow_diagonal && !options.cut_corners);
    options.chunk_size = 16;
    options.allow_diagonal = false;
    mge_grid_hierarchy* map = mge_grid_hierarchy_create(64, 64, costs, &options);
    TEST_ASSERT(map != NULL);
    TEST_ASSERT(mge_grid_hierarchy_connected(map, 0, 0, 63, 0));
    TEST_ASSERT(!mge_grid_hierarchy_connected(map, 0, 0, 32, 0));
    /* Down 63, across 63, up 63 */
    const int32_t count = mge_grid_hierarchy_find_path(map, 0, 0, 63, 0, cells, 512);
    TEST_ASSERT_EQ(count, 190);
    TEST_ASSERT(cells[0] == 0 && cells[1] == 0);
    TEST_ASSERT(cells[(count - 1) * 2] == 63 && cells[(count - 1) * 2 + 1] == 0);
    for (i = 0; i < count; ++i) TEST_ASSERT(costs[cells[i * 2 + 1] * 64 + cells[i * 2]] > 0.0f);
    TEST_ASSERT_EQ(mge_grid_hierarchy_find_path(map, 0, 0, 63, 0, cells, 2), count);
    TEST_ASSERT_EQ(mge_grid_hierarchy_find_path(map, 0, 0, 63, 0, NULL, 2), -1);

    /* The way through is closed, and another one opened */
    mge_grid_hierarchy_set_cost(map, 32, 63, 0.0f);
    TEST_ASSERT(mge_grid_hierarchy_connected(map, 0, 0, 63, 0)); /* Not yet */
    mge_grid_hierarchy_update(map);
    TEST_ASSERT(!mge_grid_hierarchy_connected(map, 0, 0, 63, 0));
    TEST_ASSERT_EQ(mge_grid_hierarchy_find_path(map, 0, 0, 63, 0, cells, 512), 0);
    mge_grid_hierarchy_set_cost(map, 32, 0, 1.0f);
    mge_grid_hierarchy_update(map);
    TEST_ASSERT_EQ(mge_grid_hierarchy_find_path(map, 0, 0, 63, 0, cells, 512), 64);
    mge_grid_hierarchy_destroy(map);

    TEST_ASSERT(mge_grid_hierarchy_create(64, 0, costs, NULL) == NULL);
    options.struct_size = 1;
    TEST_ASSERT(mge_grid_hierarchy_create(64, 64, costs, &options) == NULL);
    TEST_ASSERT(strstr(mge_last_error(), "mge_grid_hierarchy_options") != NULL);
    TEST_ASSERT_EQ(mge_grid_hierarchy_find_path(NULL, 0, 0, 1, 1, cells, 512), -1);
    TEST_ASSERT(!mge_grid_hierarchy_connected(NULL, 0, 0, 0, 0));
    mge_grid_hierarchy_set_cost(NULL, 0, 0, 1.0f);
    mge_grid_hierarchy_update(NULL);
    mge_grid_hierarchy_destroy(NULL);
    return 0;
}

static int test_nav_volume(void) {
    /* 20 × 10 × 6 cells of 0.5 from -5, 0, 0, with a wall at x = 10 that is open in the uppermost two rows */
    static uint8_t solid[20 * 10 * 6];
    int y, z, i;
    for (z = 0; z < 6; ++z)
        for (y = 0; y < 8; ++y) solid[(z * 10 + y) * 20 + 10] = 1;
    mge_nav_volume_settings settings;
    mge_nav_volume_settings_default(&settings);
    TEST_ASSERT(settings.cell_size == 1.0f && settings.agent_radius == 0.0f && settings.origin[1] == 0.0f);
    settings.origin[0] = -5.0f;
    settings.cell_size = 0.5f;
    mge_nav_volume* volume = mge_nav_volume_create(20, 10, 6, solid, &settings);
    TEST_ASSERT(volume != NULL);
    const float start[3] = {-4.0f, 1.0f, 1.5f};
    const float end[3] = {4.0f, 1.0f, 1.5f};
    const float inside[3] = {0.25f, 1.0f, 1.5f};
    TEST_ASSERT(mge_nav_volume_is_free(volume, start));
    TEST_ASSERT(!mge_nav_volume_is_free(volume, inside));

    float points[3 * 32];
    const int32_t count = mge_nav_volume_find_path(volume, start, end, NULL, points, 32);
    TEST_ASSERT(count >= 3 && count < 32);
    float highest = 0.0f;
    for (i = 0; i < count; ++i)
        if (points[i * 3 + 1] > highest) highest = points[i * 3 + 1];
    TEST_ASSERT(highest >= 4.0f); /* Over the wall */
    TEST_ASSERT(fabsf(points[0] + 4.0f) < 1e-3f && fabsf(points[(count - 1) * 3] - 4.0f) < 1e-3f);
    TEST_ASSERT_EQ(mge_nav_volume_find_path(volume, start, end, NULL, points, 1), count);
    TEST_ASSERT_EQ(mge_nav_volume_find_path(volume, start, end, NULL, NULL, 1), -1);

    float fraction = 0.0f;
    float at[3];
    TEST_ASSERT(mge_nav_volume_raycast(volume, start, end, &fraction, at));
    TEST_ASSERT(fabsf(fraction - 0.5f) < 1e-3f && fabsf(at[0]) < 1e-2f);

    /* A hole in the wall */
    mge_nav_volume_set_solid(volume, 10, 2, 3, false);
    TEST_ASSERT(mge_nav_volume_raycast(volume, start, end, NULL, NULL)); /* Not yet */
    mge_nav_volume_update(volume);
    TEST_ASSERT(!mge_nav_volume_raycast(volume, start, end, NULL, NULL));
    TEST_ASSERT_EQ(mge_nav_volume_find_path(volume, start, end, NULL, points, 32), 2);
    mge_nav_volume_destroy(volume);

    /* The same wall as two triangles, and an agent that doesn't fit over it */
    const float corners[4 * 3] = {0.1f, 0.0f, 0.0f, 0.1f, 3.9f, 0.0f, 0.1f, 3.9f, 3.0f, 0.1f, 0.0f, 3.0f};
    const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
    volume = mge_nav_volume_create_from_triangles(20, 10, 6, corners, 4, indices, 6, &settings);
    TEST_ASSERT(volume != NULL);
    TEST_ASSERT(!mge_nav_volume_is_free(volume, inside));
    TEST_ASSERT(mge_nav_volume_find_path(volume, start, end, NULL, points, 32) >= 3);
    mge_nav_volume_destroy(volume);
    settings.agent_radius = 1.2f;
    volume = mge_nav_volume_create_from_triangles(20, 10, 6, corners, 4, indices, 6, &settings);
    TEST_ASSERT_EQ(mge_nav_volume_find_path(volume, start, end, NULL, points, 32), 0);
    mge_nav_volume_destroy(volume);

    /* All free */
    volume = mge_nav_volume_create(4, 4, 4, NULL, NULL);
    TEST_ASSERT(volume != NULL);
    mge_nav_volume_destroy(volume);

    TEST_ASSERT(mge_nav_volume_create(0, 4, 4, NULL, NULL) == NULL);
    TEST_ASSERT(mge_nav_volume_create(4, 4, 1025, NULL, NULL) == NULL);
    TEST_ASSERT(mge_nav_volume_create_from_triangles(4, 4, 4, NULL, 3, indices, 3, NULL) == NULL);
    settings.struct_size = 0;
    TEST_ASSERT(mge_nav_volume_create(4, 4, 4, NULL, &settings) == NULL);
    TEST_ASSERT_EQ(mge_nav_volume_find_path(NULL, start, end, NULL, points, 32), -1);
    TEST_ASSERT(!mge_nav_volume_is_free(NULL, start));
    TEST_ASSERT(!mge_nav_volume_raycast(NULL, start, end, NULL, NULL));
    mge_nav_volume_set_solid(NULL, 0, 0, 0, true);
    mge_nav_volume_update(NULL);
    mge_nav_volume_destroy(NULL);
    return 0;
}

int test_c_nav(void) {
    if (test_navmesh() != 0) return 1;
    if (test_grid() != 0) return 1;
    if (test_grid_hierarchy() != 0) return 1;
    if (test_nav_volume() != 0) return 1;
    return 0;
}
