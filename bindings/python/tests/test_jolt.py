"""Jolt physics (#383). Builds without it (-DMGE_WITH_JOLT=ON) only have the classes."""

import math

import mge
import pytest

STEP = 1 / 60
needs_jolt = pytest.mark.skipif(not mge.jolt_available(), reason="built without Jolt")


def test_descriptions():
    ball = mge.JoltBodyDesc(mge.JoltShape.SPHERE, radius=0.25, mass=2)
    assert (ball.shape, ball.motion, ball.mass) == (mge.JoltShape.SPHERE, mge.JoltMotion.DYNAMIC, 2.0)
    assert ball.friction == 0.5 and not ball.sensor
    ball.collision_group = 3
    assert ball.collision_group == 3
    hinge = mge.JoltJointDesc(mge.JoltJointType.HINGE, axis=mge.Vec3(0, 1, 0))
    assert hinge.min_limit is None and hinge.axis.y == 1.0
    hinge.min_limit = -0.5
    assert hinge.min_limit == -0.5
    hinge.min_limit = None
    assert hinge.min_limit is None


@pytest.mark.skipif(mge.jolt_available(), reason="built with Jolt")
def test_without_jolt():
    with pytest.raises(mge.EngineError, match="MGE_WITH_JOLT"):
        mge.JoltWorld()


def floor(physics):
    half = mge.Vec3(20, 0.5, 20)
    return physics.add_body(
        mge.JoltBodyDesc(motion=mge.JoltMotion.STATIC, half_extents=half), mge.Vec3(0, -0.5, 0)
    )


def run(physics, seconds):
    for _ in range(round(seconds / STEP)):
        physics.step(STEP)


@needs_jolt
def test_bodies_and_raycast():
    physics = mge.JoltWorld()
    ground = floor(physics)
    ball = physics.add_body(mge.JoltBodyDesc(mge.JoltShape.SPHERE), mge.Vec3(0, 5, 0))
    assert physics.body_count == 2
    run(physics, 3)
    position, rotation = physics.transform(ball)
    assert position.y == pytest.approx(0.5, abs=0.05)
    assert isinstance(rotation, mge.Quat)

    hit = physics.raycast(mge.Vec3(0, 10, 0), mge.Vec3(0, -2, 0))
    assert hit.body == ball and hit.normal.y == pytest.approx(1.0, abs=0.01)
    assert hit.distance == pytest.approx(9.0, abs=0.05) and hit.point.y == pytest.approx(1.0, abs=0.05)
    assert physics.raycast(mge.Vec3(0, 10, 0), mge.Vec3(0, 1, 0)) is None
    with pytest.raises(ValueError):
        physics.raycast(mge.Vec3(0, 0, 0), mge.Vec3(0, 0, 0))

    physics.set_transform(ball, position=mge.Vec3(3, 8, 0))
    assert physics.transform(ball)[0].x == 3.0
    physics.set_velocity(ball, mge.Vec3(0, 0, 2))
    assert physics.velocity(ball).z == pytest.approx(2.0)
    physics.add_impulse(ball, mge.Vec3(5000, 0, 0))
    assert physics.velocity(ball).x > 1
    before = physics.velocity(ball).x
    physics.add_force(ball, mge.Vec3(-50000, 0, 0))
    physics.step(STEP)
    assert physics.velocity(ball).x < before

    physics.remove_body(ball)
    assert physics.body_count == 1
    for call in (physics.transform, physics.velocity, physics.remove_body):
        with pytest.raises(KeyError):
            call(ball)
    assert physics.transform(ground)[0].y == -0.5


@needs_jolt
def test_joints():
    physics = mge.JoltWorld(gravity=mge.Vec3(0, 0, 0))
    box = physics.add_body(mge.JoltBodyDesc(mass=1), mge.Vec3(0, 0, 0))
    hinge = physics.add_joint(
        box,
        None,  # The world
        mge.JoltJointDesc(mge.JoltJointType.HINGE, axis=mge.Vec3(0, 1, 0), motor=True, motor_speed=1.0),
    )
    run(physics, 1)
    assert abs(physics.joint_position(hinge)) == pytest.approx(1.0, abs=0.1)
    assert not physics.joint_is_broken(hinge)
    physics.remove_joint(hinge)
    assert physics.joint_position(hinge) == 0.0 and not physics.joint_is_broken(hinge)

    other = physics.add_body(mge.JoltBodyDesc(mass=1), mge.Vec3(3, 0, 0))
    slider = physics.add_joint(
        other, box, mge.JoltJointDesc(mge.JoltJointType.SLIDER, axis=mge.Vec3(1, 0, 0), max_limit=0.5)
    )
    weak = physics.add_joint(other, box, mge.JoltJointDesc(mge.JoltJointType.BALL, break_force=1.0))
    physics.add_impulse(other, mge.Vec3(20, 0, 0))
    run(physics, 0.5)
    assert physics.joint_is_broken(weak) and not physics.joint_is_broken(slider)
    assert abs(physics.joint_position(slider)) <= 0.6
    physics.remove_joint(weak)  # Already gone
    with pytest.raises(KeyError):
        physics.joint_position(12345)
    with pytest.raises(KeyError):
        physics.add_joint(box, 12345, mge.JoltJointDesc())


@needs_jolt
def test_entities():
    class Game(mge.Application):
        def on_init(self):
            self.physics = mge.JoltWorld()
            floor(self.physics)
            self.crate = self.world.create()
            tilted = mge.Transform(mge.Vec3(0, 3, 0))
            tilted.rotation = mge.Quat(0, 0, math.sin(0.3), math.cos(0.3))
            self.world.add(self.crate, tilted)
            self.physics.set_body(self.world, self.crate, mge.JoltBodyDesc(restitution=0.1))
            assert self.physics.body_of(self.world, self.crate) is None

        def on_fixed_update(self, dt):
            self.physics.step_world(self.world, dt)

    app = Game(headless=True, max_frames=240)
    app.set_manual_clock(STEP)
    seen = {}

    def check():
        body = app.physics.body_of(app.world, app.crate)
        seen["same"] = app.physics.transform(body)[0].y == app.world.get(app.crate, mge.Transform).position.y
        seen["y"] = app.world.get(app.crate, mge.Transform).position.y
        app.world.destroy(app.crate)
        app.physics.step_world(app.world, STEP)
        seen["left"] = app.physics.body_count
        with pytest.raises(ValueError):
            app.physics.set_body(app.world, app.crate, mge.JoltBodyDesc())

    app.on_shutdown = check
    assert app.run() == 0
    assert seen["same"] and seen["y"] == pytest.approx(0.5, abs=0.05)  # It lies flat on the floor
    assert seen["left"] == 1
    with pytest.raises(TypeError):
        app.physics.step_world(None, STEP)
