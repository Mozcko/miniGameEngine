"""Ropes and cloths (mirrors tests/c/test_c_soft_body.c)"""

import math

import pytest

import mge
from mge import Vec3

DT = 1.0 / 60.0


def length_of(points):
    return sum(math.dist((a.x, a.y, a.z), (b.x, b.y, b.z)) for a, b in zip(points, points[1:]))


def test_rope():
    world = mge.Application(headless=True).world
    physics = mge.PhysicsWorld()
    hook = world.create()
    world.add(hook, mge.Transform(position=Vec3(2, 5, 0)))
    entity = world.create()
    world.add(entity, mge.SoftBody.rope(Vec3(0, 5, 0), Vec3(2, 5, 0), 21, length=3))
    rope = world.get(entity, mge.SoftBody)
    assert rope.columns == 21 and rope.rows == 1 and rope.radius == pytest.approx(0.03)
    rope.pin(0)
    rope.pin(20, world, hook)
    assert rope.pinned(20) and not rope.pinned(19)
    with pytest.raises(IndexError):
        rope.pin(21)
    with pytest.raises(ValueError):
        rope.pin(1, world, entity)  # It has no Transform
    with pytest.raises(ValueError):
        rope.pin(1, entity=hook)

    world.get(hook, mge.Transform).position = Vec3(2, 7, 0)
    for _ in range(120):
        physics.step(world, DT)
    points = world.get(entity, mge.SoftBody).positions
    assert points[0].y == pytest.approx(5, abs=1e-3) and points[20].y == pytest.approx(7, abs=1e-3)
    assert points[10].y < 5.9
    assert length_of(points) == pytest.approx(3, abs=0.05)

    rope = world.get(entity, mge.SoftBody)
    rope.unpin(20)
    rope.gravity_scale = 0
    rope.damping = 100
    rope.shift(Vec3(0, 10, 0))
    rope.wake()
    for _ in range(60):
        physics.step(world, DT)
    points = world.get(entity, mge.SoftBody).positions
    assert points[0].y == pytest.approx(15, abs=1e-3) and points[8].y > 14

    world.get(entity, mge.SoftBody).positions = [Vec3(0, 0.1 * i, 0) for i in range(21)]
    with pytest.raises(ValueError):
        world.get(entity, mge.SoftBody).positions = points[:3]
    with pytest.raises(ValueError):
        mge.SoftBody.rope(Vec3(0, 0, 0), Vec3(1, 0, 0), 1)
    world.remove(entity, mge.SoftBody)
    assert not world.has(entity, mge.SoftBody)


def test_flag_and_mesh():
    world = mge.Application(headless=True).world
    physics = mge.PhysicsWorld()
    flag = mge.SoftBody.cloth(Vec3(0, 3, 0), Vec3(0, 0, 1), Vec3(0, -1, 0), 9, 7)
    flag.pin(0)
    flag.pin(flag.particle(0, 6))
    entity = world.create()
    world.add(entity, flag)
    physics.wind = Vec3(15, 0, 0)
    physics.soft_substeps = 10
    assert physics.wind.x == 15 and physics.soft_substeps == 10
    for _ in range(90):
        physics.step(world, DT)
    flag = world.get(entity, mge.SoftBody)
    assert flag.positions[8].x > 0.4 and abs(flag.positions[0].x) < 1e-3 and not flag.sleeping

    # Headless it isn't drawn, but it is made all the same
    mesh = mge.Mesh.create_dynamic()
    mesh.update_soft_body(flag, alpha=0.5, color=mge.Vec4(1, 0, 0, 1))
    with pytest.raises(ValueError):
        mge.Mesh.create_cube().update_soft_body(flag)
    with pytest.raises(ValueError):
        mge.SoftBody.cloth(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(0, 1, 0), 9, 1)
