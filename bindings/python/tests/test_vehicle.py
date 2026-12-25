"""Forces, raycasts, vehicles and the chase camera (mirrors tests/c/test_c_vehicle.c)"""

import pytest

import mge
from mge import Vec3

DT = 1.0 / 60.0


def spawn(world, body, position):
    entity = world.create()
    world.add(entity, mge.Transform(position=Vec3(*position)))
    world.add(entity, body)
    return entity


def ground_world():
    registry = mge.BlockRegistry()
    stone = registry.register_block("stone", mge.BlockDesc())
    return mge.VoxelWorld(registry, lambda x, y, z: stone if y < 0 else 0)


def test_forces_and_rays():
    world = mge.Application(headless=True).world
    voxels = ground_world()
    physics = mge.PhysicsWorld()
    box = mge.RigidBody.box(Vec3(0.5, 0.5, 0.5), 2)
    held = spawn(world, box, (20, 10, 0))
    spun = spawn(world, box, (30, 10, 0))
    up = Vec3(0, 56, 0)
    for step in range(30):
        world.get(held, mge.RigidBody).add_force(up)
        if step < 5:
            transform = world.get(spun, mge.Transform)
            world.get(spun, mge.RigidBody).add_force(up, point=Vec3(31, 10, 0), transform=transform)
        physics.step(world, DT, voxels)
    assert world.get(held, mge.Transform).position.y == pytest.approx(10, abs=0.01)
    assert world.get(spun, mge.RigidBody).angular_velocity.z > 1
    with pytest.raises(ValueError):
        world.get(held, mge.RigidBody).add_force(up, point=Vec3(0, 0, 0))

    above, down = Vec3(20, 15, 0), Vec3(0, -2, 0)
    hit = physics.raycast(world, above, down, 50, voxels=voxels)
    assert hit.entity == held and hit.distance == pytest.approx(4.5, abs=0.02)
    assert hit.normal.y == pytest.approx(1, abs=0.01)
    hit = physics.raycast(world, above, down, 50, ignore=held, voxels=voxels)
    assert hit.entity is None and hit.distance == pytest.approx(15) and hit.point.x == pytest.approx(20)
    assert physics.raycast(world, above, down, 50, ignore=held) is None
    with pytest.raises(ValueError):
        physics.raycast(world, above, Vec3(0, 0, 0), 50)


def test_a_car_drives_brakes_and_turns():
    world = mge.Application(headless=True).world
    voxels = ground_world()
    physics = mge.PhysicsWorld()
    vehicle = mge.Vehicle.car(1.6, 2.6, -0.1, 0.35, mge.VehicleDrive.FRONT)
    wheels = vehicle.wheels
    assert [w.driven for w in wheels] == [True, True, False, False]
    assert wheels[2].handbrake and wheels[0].attach.x == pytest.approx(-0.8)
    for wheel in wheels:
        wheel.suspension_length = 0.25
    vehicle.wheels = wheels
    vehicle.top_speed = 20
    car = spawn(world, mge.RigidBody.box(Vec3(0.9, 0.35, 2), 1200), (0, 0.8, 0))
    world.add(car, vehicle)

    vehicle = world.get(car, mge.Vehicle)
    vehicle.throttle = 1
    for _ in range(300):
        physics.step(world, DT, voxels)
    assert 17 < vehicle.speed < 20.5 and vehicle.grounded_wheels == 4
    transform = world.get(car, mge.Transform)
    assert transform.position.z < -40 and abs(transform.position.x) < 0.1
    wheel = vehicle.wheels[1]
    assert wheel.grounded and wheel.ground is None and wheel.contact_normal.y > 0.99
    assert wheel.suspension_length == 0.25 and wheel.load > 1000
    assert wheel.spin * 0.35 == pytest.approx(vehicle.speed, abs=1)
    assert vehicle.wheel_pose(1, transform).position.y == pytest.approx(0.35, abs=0.03)

    # On ice it can hardly brake
    vehicle.throttle, vehicle.brake, vehicle.steer = 0, 1, 1
    vehicle.set_grip(0.05)
    for _ in range(60):
        physics.step(world, DT, voxels)
    assert vehicle.speed > 15
    vehicle.set_grip(1.2)
    for _ in range(120):
        physics.step(world, DT, voxels)
    assert abs(vehicle.speed) < 0.1 and vehicle.wheels[0].steer_angle > 0.3
    vehicle.set_grip(0.5, wheel=3)
    assert [round(w.grip, 2) for w in vehicle.wheels] == [1.2, 1.2, 1.2, 0.5]
    for wrong in (lambda: vehicle.set_grip(1, wheel=4), lambda: vehicle.wheel_pose(4, transform)):
        with pytest.raises(IndexError):
            wrong()
    world.remove(car, mge.Vehicle)
    assert not world.has(car, mge.Vehicle)


def test_chase_camera():
    app = mge.Application(headless=True)
    config = mge.ChaseConfig()
    config.distance = 8
    camera = mge.ChaseCamera(config)
    position, ahead = Vec3(1, 0, 2), mge.Quat()
    camera.snap(position, ahead)
    assert (camera.position.x, camera.position.z) == pytest.approx((1, 10)) and camera.fov == 60
    for _ in range(300):
        camera.update(DT, position, ahead, Vec3(0, 0, -40))
    assert camera.fov == pytest.approx(72, abs=0.1) and camera.position.z == pytest.approx(11, abs=0.02)
    eyes = app.world.create()
    camera.apply(app, eyes)
    assert app.world.get(eyes, mge.Transform).position.z == camera.position.z
    camera.look_back = True
    camera.snap(position, ahead)
    assert camera.look_back and camera.position.z < 0 and camera.look_direction.z > 0
