"""Camera rigs: ThirdPersonCamera and Camera2D (mirrors the C API camera tests)."""

import pytest

import mge


def test_third_person_camera_follows_and_orbits():
    config = mge.ThirdPersonConfig()
    config.distance = 4.0
    config.follow_smoothing = 0.0  # Snap
    config.rotation_smoothing = 0.0
    cam = mge.ThirdPersonCamera(config, yaw_degrees=-90.0, pitch_degrees=0.0)
    target = mge.Vec3(1.0, 0.0, 2.0)
    cam.snap(target)
    # Behind the target (looking towards -Z) at the pivot height
    assert cam.position.z == pytest.approx(target.z + 4.0, abs=1e-3)
    assert cam.position.y == pytest.approx(config.pivot_offset.y, abs=1e-3)
    fwd = cam.flat_forward()
    assert fwd.z == pytest.approx(-1.0, abs=1e-4) and fwd.y == pytest.approx(0.0)
    assert cam.right().x == pytest.approx(1.0, abs=1e-4)

    yaw = cam.yaw
    cam.update(1.0 / 60.0, target, look_x=100.0)
    assert cam.yaw != pytest.approx(yaw)

    cam.set_distance(6.0)
    cam.update(1.0 / 60.0, target)
    v = cam.view()
    # The view matrix maps the camera position to the origin
    p = cam.position
    o = v @ mge.Vec4(p.x, p.y, p.z, 1.0)
    assert (o.x, o.y, o.z) == pytest.approx((0.0, 0.0, 0.0), abs=1e-3)


class CameraApp(mge.Application):
    def __init__(self):
        super().__init__(title="Cams", headless=True, max_frames=2)
        self.cam = mge.ThirdPersonCamera()
        self.entity = None

    def on_init(self):
        self.entity = self.world.create()
        self.cam.snap(mge.Vec3(0.0, 0.0, 0.0))
        self.cam.apply(self, self.entity)
        return True


def test_third_person_apply_writes_entity_transform():
    app = CameraApp()
    assert app.run() == 0
    t = app.world.get(app.entity, mge.Transform)
    assert t.position.z == pytest.approx(app.cam.position.z, abs=1e-4)


def test_camera2d_follow_bounds_and_conversions():
    cam = mge.Camera2D(800, 600)
    cam.zoom = 2.0
    cam.position = mge.Vec2(100.0, 50.0)
    centre = cam.world_to_screen(mge.Vec2(100.0, 50.0))
    assert centre.x == pytest.approx(400.0) and centre.y == pytest.approx(300.0)
    back = cam.screen_to_world(mge.Vec2(500.0, 300.0))
    assert back.x == pytest.approx(150.0) and back.y == pytest.approx(50.0)

    cam.set_follow(10.0, 10.0, 0.0)  # Snap outside a 10-unit deadzone
    cam.follow(mge.Vec2(105.0, 50.0), 1.0 / 60.0)
    assert cam.position.x == pytest.approx(100.0)  # Inside the deadzone
    cam.follow(mge.Vec2(200.0, 50.0), 1.0 / 60.0)
    assert cam.position.x == pytest.approx(190.0)

    cam.set_bounds(True, 0.0, 0.0, 1000.0, 1000.0)
    cam.follow(mge.Vec2(5000.0, 500.0), 1.0 / 60.0)
    assert cam.position.x == pytest.approx(1000.0 - 200.0)  # Half the view (800 px / zoom 2) stays inside

    cam.shake(5.0, 0.2, seed=3)
    assert cam.shaking
    for _ in range(30):
        cam.update(1.0 / 60.0)
    assert not cam.shaking
