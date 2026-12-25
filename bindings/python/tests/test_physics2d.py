"""2D rigid bodies (mirrors tests/c/test_c_physics2d.c)"""

import pytest

import mge
from mge import Collider2D, Joint2DDesc, Joint2DType, RigidBody2D, Tile2D, Vec2

DT = 1.0 / 60.0


def spawn(world, collider, x, y, mass=1.0):
    entity = world.create()
    world.add(entity, mge.Transform(position=mge.Vec3(x, y, 0)))
    world.add(entity, collider)
    world.add(entity, RigidBody2D(mass=mass))
    return entity


def test_shapes_check_their_corners():
    corners = [Vec2(0, 0), Vec2(2, 0), Vec2(2, 2), Vec2(0, 2), Vec2(1, 1)]
    square = Collider2D.polygon(corners)
    assert square.shape == mge.Shape2D.POLYGON and square.rotates and len(square.corners) == 4
    with pytest.raises(ValueError):
        Collider2D.polygon([Vec2(0, 0), Vec2(1, 1), Vec2(2, 2)])
    assert not Collider2D().rotates and Collider2D.circle(2, rotates=False).radius == 2
    for wrong in ({"substeps": 0}, {"unit": 0}):
        with pytest.raises(ValueError):
            mge.PhysicsWorld2D(**wrong)


def test_bodies_rest_on_tiles_enter_triggers_and_sleep():
    world = mge.Application(headless=True).world
    physics = mge.PhysicsWorld2D(gravity=Vec2(0, 20), substeps=6)
    rows = [[] for _ in range(5)] + [[Tile2D.SOLID] * 12]
    rows[2] = [Tile2D.EMPTY, Tile2D.EMPTY, Tile2D.ONE_WAY]
    physics.set_tiles(rows)
    physics.sleep_delay = 0.25
    triangle = Collider2D.polygon([Vec2(0, -0.6), Vec2(0.6, 0.3), Vec2(-0.6, 0.3)])
    on_platform = spawn(world, triangle, 2.5, 1)
    on_ground = spawn(world, Collider2D.box(Vec2(0.5, 0.5)), 6, 4.5)
    trigger = spawn(world, Collider2D.box(Vec2(0.5, 0.5), is_trigger=True), 2.5, 1.8, mass=0)
    events = []
    for _ in range(90):
        physics.step(world, DT)
        events += [(e.trigger, e.other, e.entered) for e in physics.trigger_events]
    assert events == [(trigger, on_platform, True)]
    assert world.get(on_platform, mge.Transform).position.y == pytest.approx(1.7, abs=0.01)
    body = world.get(on_platform, RigidBody2D)
    assert body.grounded and body.sleeping and physics.sleeping_count == 2

    hit = physics.raycast(Vec2(6, 2), Vec2(0, 1), 10)
    assert hit.entity == on_ground and hit.distance == pytest.approx(2, abs=0.01)
    hit = physics.raycast(Vec2(8, 2), Vec2(0, 1), 10)
    assert hit.entity is None and hit.normal.y == -1
    assert physics.raycast(Vec2(8, 2), Vec2(0, 1), 1) is None

    body = world.get(on_ground, RigidBody2D)
    with pytest.raises(ValueError):
        body.apply_impulse(Vec2(3, 0), Vec2(6, 4))
    body.apply_impulse(
        Vec2(3, 0), Vec2(6, 4), world.get(on_ground, Collider2D), world.get(on_ground, mge.Transform)
    )
    assert body.angular_velocity == pytest.approx(9, abs=0.05)
    assert world.has(on_ground, Collider2D)
    world.remove(on_ground, RigidBody2D)
    assert not world.has(on_ground, RigidBody2D)


def test_joints_hold_turn_and_break():
    world = mge.Application(headless=True).world
    physics = mge.PhysicsWorld2D()
    physics.set_tiles([])
    hanging = spawn(world, Collider2D.capsule(0.1, 1), 0, 2)
    physics.add_joint(world, hanging, None, Joint2DDesc(Joint2DType.DISTANCE, anchor=Vec2(0, 2)))
    wheel = spawn(world, Collider2D.circle(0.2), 5, 0)
    motor = Joint2DDesc(Joint2DType.REVOLUTE, anchor=Vec2(5, 0), motor=True, motor_speed=1)
    axle = physics.add_joint(world, wheel, None, motor)
    load = spawn(world, Collider2D.circle(0.2), 9, 0)
    weak = physics.add_joint(world, load, None, Joint2DDesc(break_force=5))
    assert physics.joint_count == 3
    broken = []
    for _ in range(60):
        physics.step(world, DT)
        broken += physics.broken_joints
    assert broken == [weak] and not physics.joint_exists(weak)
    assert world.get(hanging, mge.Transform).position.y == pytest.approx(2, abs=0.01)
    assert physics.joint_angle(axle) == pytest.approx(1, abs=0.02)
    physics.set_motor(axle, False)
    with pytest.raises(KeyError):
        physics.set_motor(weak, True, 1)
    physics.remove_joint(axle)
    assert not physics.joint_exists(axle)
    with pytest.raises(ValueError):
        physics.add_joint(world, load, load, Joint2DDesc())
