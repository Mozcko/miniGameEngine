"""Navigation: NavMesh, grid A* and flow fields (mirrors tests/c/test_c_nav.c)."""

import math

import pytest

import mge


def floor_mesh():
    # Two 10x10 squares with a 2-unit gap between them (x in [0, 10] and [12, 22])
    positions = []
    indices = []
    for x0 in (0.0, 12.0):
        base = len(positions)
        positions += [mge.Vec3(x0, 0, 0), mge.Vec3(x0, 0, 10), mge.Vec3(x0 + 10, 0, 10), mge.Vec3(x0 + 10, 0, 0)]
        indices += [base, base + 1, base + 2, base, base + 2, base + 3]
    return mge.NavMesh(positions, indices)


def test_navmesh_paths_links_and_queries():
    mesh = floor_mesh()
    assert mesh.triangle_count == 4
    assert mesh.region_count == 2

    path = mesh.find_path(mge.Vec3(1, 0, 1), mge.Vec3(9, 0, 9))
    assert path.found and len(path) >= 2
    assert path.length == pytest.approx(math.hypot(8, 8), rel=1e-3)

    assert not mesh.find_path(mge.Vec3(1, 0, 1), mge.Vec3(20, 0, 5)).found  # Separate regions
    link = mesh.add_link(mge.Vec3(9.5, 0, 5), mge.Vec3(12.5, 0, 5), bidirectional=True, user_id=7)
    assert link >= 0
    jump = mesh.find_path(mge.Vec3(1, 0, 5), mge.Vec3(20, 0, 5))
    assert jump.found and link in jump.links

    hit = mesh.raycast(mge.Vec3(5, 0, 5), mge.Vec3(15, 0, 5))
    assert hit.hit and hit.fraction < 1.0
    assert hit.position.x == pytest.approx(10.0, abs=0.05)

    near = mesh.find_nearest(mge.Vec3(11, 0, 5), 2.0)
    assert near is not None
    assert mesh.find_nearest(mge.Vec3(50, 0, 5), 1.0) is None

    with pytest.raises(ValueError):
        mge.NavMesh([mge.Vec3(0, 0, 0)], [0])


def test_grid_path_and_flow_field():
    w, h = 5, 3
    costs = [1.0] * (w * h)
    for y in range(2):  # Wall at x = 2, open at the bottom row
        costs[y * w + 2] = 0.0
    path = mge.find_grid_path(w, h, costs, (0, 0), (4, 0))
    assert path[0] == (0, 0) and path[-1] == (4, 0)
    assert all(costs[y * w + x] > 0 for x, y in path)
    assert len(mge.find_grid_path(w, h, costs, (0, 0), (4, 0), uniform_cost=True)) == len(path)
    assert mge.find_grid_path(w, h, [0.0] * (w * h), (0, 0), (4, 0)) == []
    with pytest.raises(ValueError):
        mge.find_grid_path(w, h, [1.0], (0, 0), (1, 0))

    field = mge.FlowField(w, h, costs, [(4, 0)])
    assert field.distance(4, 0) == 0.0
    assert math.isinf(field.distance(2, 0))  # Blocked
    assert field.next(4, 0) is None
    cell = (0, 0)
    for _ in range(20):
        nxt = field.next(*cell)
        if nxt is None:
            break
        cell = nxt
    assert cell == (4, 0)
    d = field.direction(4, 2)
    assert d.y < 0  # Up towards the goal row
    with pytest.raises(ValueError):
        mge.FlowField(w, h, costs, [(2, 0)])  # Goal on a wall


def test_grid_hierarchy():
    # 64 x 64, a wall in column 32 except the last row
    n = 64
    costs = [1.0] * (n * n)
    for y in range(n - 1):
        costs[y * n + 32] = 0.0
    grid = mge.GridHierarchy(n, n, costs, chunk_size=16, allow_diagonal=False)
    assert grid.connected((0, 0), (63, 0)) and not grid.connected((0, 0), (32, 0))
    path = grid.find_path((0, 0), (63, 0))
    assert len(path) == 190 and path[0] == (0, 0) and path[-1] == (63, 0)
    assert all(costs[y * n + x] > 0 for x, y in path)

    grid.set_cost((32, 63), 0.0)
    assert grid.connected((0, 0), (63, 0))  # Not yet
    grid.update()
    assert not grid.connected((0, 0), (63, 0)) and grid.find_path((0, 0), (63, 0)) == []
    with pytest.raises(ValueError):
        mge.GridHierarchy(n, n, [1.0])


def test_nav_volume():
    # 20 x 10 x 6 cells of 0.5 from -5, 0, 0, with a wall at x = 10 that is open in the uppermost two rows
    size = (20, 10, 6)
    solid = bytearray(20 * 10 * 6)
    for z in range(6):
        for y in range(8):
            solid[(z * 10 + y) * 20 + 10] = 1
    volume = mge.NavVolume(size, bytes(solid), origin=mge.Vec3(-5, 0, 0), cell_size=0.5)
    start, end = mge.Vec3(-4, 1, 1.5), mge.Vec3(4, 1, 1.5)
    assert volume.is_free(start) and not volume.is_free(mge.Vec3(0.25, 1, 1.5))
    path = volume.find_path(start, end)
    assert path.found and max(p.y for p in path.points) >= 4.0  # Over the wall
    hit = volume.raycast(start, end)
    assert hit.hit and hit.fraction == pytest.approx(0.5, abs=1e-3)
    same = mge.NavVolume(size, list(solid), origin=mge.Vec3(-5, 0, 0), cell_size=0.5)
    assert same.find_path(start, end).length == path.length

    volume.set_solid((10, 2, 3), False)
    assert volume.raycast(start, end).hit  # Not yet
    volume.update()
    assert not volume.raycast(start, end).hit and len(volume.find_path(start, end)) == 2

    wall = [mge.Vec3(0.1, 0, 0), mge.Vec3(0.1, 3.9, 0), mge.Vec3(0.1, 3.9, 3), mge.Vec3(0.1, 0, 3)]
    triangles = [0, 1, 2, 0, 2, 3]
    for radius, found in ((0.0, True), (1.2, False)):  # The large one doesn't fit over the wall
        volume = mge.NavVolume.from_triangles(
            size, wall, triangles, origin=mge.Vec3(-5, 0, 0), cell_size=0.5, agent_radius=radius
        )
        assert volume.find_path(start, end).found == found

    assert mge.NavVolume((4, 4, 4)).find_path(mge.Vec3(0.5, 0.5, 0.5), mge.Vec3(3.5, 3.5, 3.5)).found
    with pytest.raises(ValueError):
        mge.NavVolume((4, 4, 1025))
    with pytest.raises(ValueError):
        mge.NavVolume((4, 4, 4), b"12")
    with pytest.raises(IndexError):
        mge.NavVolume.from_triangles((4, 4, 4), wall, [0, 1, 9])
