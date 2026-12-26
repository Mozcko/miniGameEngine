"""Volumetric fog (#527)"""

import pytest

import mge
from mge import Lighting, Mat4, Vec3, VolumetricFog
from test_render_setup import read_png


def test_settings():
    fog = VolumetricFog(density=0.1, cells=(32, 18, 24), samples=4)
    assert fog.enabled and fog.cells == (32, 18, 24) and fog.samples == 4 and fog.color.x == 1
    assert fog.density == pytest.approx(0.1)
    fog.cells = (1, 2, 3)
    fog.wind = Vec3(1, 2, 3)
    assert fog.cells[2] == 3 and fog.wind.z == 3

    class Game(mge.Application):
        def on_init(self):
            self.renderer.set_volumetric_fog(fog)
            self.renderer.set_volumetric_fog(None)
            self.done = True
            return True

    app = Game(headless=True, max_frames=1)
    app.run()
    assert app.done


class SmokeApp(mge.Application):
    """White boxes in even light and black smoke that takes half of it every 10 m."""

    def __init__(self):
        super().__init__(width=64, height=64, max_frames=4)

    def on_init(self):
        r = self.renderer
        self.cube = r.create_cube(1)
        r.set_camera(Mat4.look_at(Vec3(0, 0, 0), Vec3(0, 0, -1), Vec3(0, 1, 0)), Mat4.perspective(0.84, 1.0, 1, 100))
        r.sky_enabled = False
        r.set_lighting(Lighting(sun_intensity=0.0, sky_ambient=Vec3(1, 1, 1), ground_ambient=Vec3(1, 1, 1)))
        r.set_volumetric_fog(VolumetricFog(density=0.06931, color=Vec3(0, 0, 0), distance=40, cells=(8, 8, 64)))
        return True

    def on_render(self):
        for x, size, front in ((-4, 8, -10), (8, 16, -20)):
            model = Mat4.translate(Vec3(x, 0, front - 0.5)) * Mat4.scale(Vec3(size, size, 1))
            self.renderer.draw_mesh(self.cube, model, mge.Vec4(1, 1, 1, 1))


def test_drawing(tmp_path, monkeypatch):
    """In the captured pixels (needs a Vulkan device, e.g. lavapipe)."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("MGE_CAPTURE", f"3:{tmp_path}")
    if SmokeApp().run() != 0:
        pytest.skip("no GPU")
    _, _, pixel = read_png(tmp_path / "frame_3.png")
    assert abs(pixel(26, 32)[0] - 127) <= 3
    assert abs(pixel(38, 32)[0] - 64) <= 3
