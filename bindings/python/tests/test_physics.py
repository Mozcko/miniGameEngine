"""Rigid bodies on the engine's own solver (#507)"""

import math

import pytest

import mge

DT = 1.0 / 60.0


def spawn(world, body, position):
    entity = world.create()
    world.add(entity, mge.Transform(position=mge.Vec3(*position)))
    world.add(entity, body)
    return entity


def ground_world():
    registry = mge.BlockRegistry()
    stone = registry.register_block("stone", mge.BlockDesc())
    return mge.VoxelWorld(registry, lambda x, y, z: stone if y < 0 else 0)


def test_factories_make_bodies_that_rotate():
    box = mge.RigidBody.box(mge.Vec3(1, 2, 3), 5)
    assert box.rotates and box.shape == mge.BodyShape.BOX and box.mass == 5
    assert box.half_extents.y == 2
    capsule = mge.RigidBody.capsule(radius=0.25, height=2)
    assert capsule.shape == mge.BodyShape.CAPSULE and capsule.height == 2 and capsule.radius == 0.25
    assert mge.RigidBody.sphere(2).radius == 2
    assert not mge.RigidBody().rotates and mge.RigidBody().mesh is None


def test_a_box_pushed_at_the_top_tips_over_on_blocks():
    world = mge.Application(headless=True).world
    voxels = ground_world()
    physics = mge.PhysicsWorld(substeps=6)
    assert physics.substeps == 6 and physics.gravity.y == -28
    entity = spawn(world, mge.RigidBody.box(mge.Vec3(0.1, 0.6, 0.5)), (0, 0.6, 0))
    body, transform = world.get(entity, mge.RigidBody), world.get(entity, mge.Transform)
    body.apply_impulse(mge.Vec3(1.5, 0, 0), point=mge.Vec3(0, 1.1, 0), transform=transform)
    assert body.velocity.x > 1.4 and body.angular_velocity.z < -1
    for _ in range(90):
        physics.step(world, DT, voxels)
    transform = world.get(entity, mge.Transform)
    assert transform.position.y == pytest.approx(0.1, abs=0.02)
    assert abs(transform.rotation.z) == pytest.approx(math.sqrt(0.5), abs=0.02)
    assert world.get(entity, mge.RigidBody).grounded


def test_a_ball_rolls_on_a_mesh():
    world = mge.Application(headless=True).world
    physics = mge.PhysicsWorld(gravity=mge.Vec3(0, -10, 0))
    corners = [mge.Vec3(-9, 1, -9), mge.Vec3(9, 1, -9), mge.Vec3(9, 1, 9), mge.Vec3(-9, 1, 9)]
    mesh = mge.CollisionMesh(corners, [0, 2, 1, 0, 3, 2])
    assert mesh.triangle_count == 2
    level = spawn(world, mge.RigidBody.static_mesh(mesh), (0, 0, 0))
    del mesh  # The body keeps the triangles
    assert world.get(level, mge.RigidBody).mesh.triangle_count == 2
    ball = mge.RigidBody.sphere(0.5)
    ball.velocity = mge.Vec3(3, 0, 0)
    entity = spawn(world, ball, (0, 1.5, 0))
    for _ in range(60):
        physics.step(world, DT)
    assert world.get(entity, mge.Transform).position.y == pytest.approx(1.5, abs=0.02)
    rolling = world.get(entity, mge.RigidBody)
    assert rolling.angular_velocity.z == pytest.approx(-rolling.velocity.x / 0.5, abs=0.1)


def test_bodies_at_rest_sleep_until_something_disturbs_them():
    world = mge.Application(headless=True).world
    physics = mge.PhysicsWorld()
    assert physics.sleep_velocity == pytest.approx(0.05) and physics.sleep_delay == 0.5
    voxels = ground_world()
    entity = spawn(world, mge.RigidBody.box(mge.Vec3(0.5, 0.5, 0.5)), (0, 0.5, 0))
    for _ in range(60):
        physics.step(world, DT, voxels)
    body = world.get(entity, mge.RigidBody)
    assert body.can_sleep and body.sleeping and physics.sleeping_count == 1
    body.apply_impulse(mge.Vec3(0, 3, 0))
    physics.step(world, DT, voxels)
    body = world.get(entity, mge.RigidBody)
    assert not body.sleeping and body.velocity.y > 1
    physics.sleep_velocity = 0  # Never
    for _ in range(120):
        physics.step(world, DT, voxels)
    assert physics.sleeping_count == 0
    body.wake()


def test_errors():
    with pytest.raises(ValueError):
        mge.CollisionMesh([], [])
    with pytest.raises(IndexError):
        mge.CollisionMesh([mge.Vec3(0, 0, 0)], [0, 1, 2])
    with pytest.raises(ValueError):
        mge.RigidBody.box(mge.Vec3(1, 1, 1)).apply_impulse(mge.Vec3(1, 0, 0), point=mge.Vec3(0, 0, 0))
    world = mge.Application(headless=True).world
    with pytest.raises(ValueError):
        mge.PhysicsWorld().step(world, -1)
    with pytest.raises((TypeError, RuntimeError)):
        mge.PhysicsWorld().step(world, DT, voxels=3)
