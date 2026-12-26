"""Water, reflection probes and reflections of what is in view (#526)."""

import math

import mge
import pytest
from mge import Lighting, Mat4, ReflectionProbe, ScreenReflections, Vec2, Vec3, Water

from test_render_setup import read_png


def test_waves():
    w = Water(wave_height=0.5, wave_direction=Vec2(0, 1))
    assert w.wave_height == 0.5 and w.wave_direction.y == 1 and w.screen_reflections
    heights = [w.height_at(x * 0.37, 2, 3) for x in range(400)]
    assert 0.15 < max(heights) <= 0.5 and -0.5 <= min(heights) < -0.15
    n = w.normal_at(4, 2, 3)
    slope = (w.height_at(4.01, 2, 3) - w.height_at(3.99, 2, 3)) / 0.02
    assert math.isclose(-n.x / n.y, slope, abs_tol=0.001)
    w.wave_height = 0
    assert w.height_at(4, 2, 3) == 0
    w.absorption = Vec3(1, 2, 3)
    assert w.absorption.z == 3


def test_components_and_settings():
    class Game(mge.Application):
        def on_init(self):
            e = self.world.create()
            self.world.add(e, ReflectionProbe(size=Vec3(4, 3, 5), layers=2))
            probe = self.world.get(e, ReflectionProbe)
            probe.revision += 1
            assert self.world.get(e, ReflectionProbe).revision == 1 and probe.size.y == 3
            self.world.remove(e, ReflectionProbe)
            assert not self.world.has(e, ReflectionProbe)
            self.renderer.set_screen_reflections(ScreenReflections(steps=20))
            self.renderer.set_screen_reflections(None)
            self.renderer.refresh_probes()
            self.done = True
            return True

    app = Game(headless=True, max_frames=1)
    app.run()
    assert app.done


class PoolApp(mge.Application):
    """On the left a pool with a yellow bottom, on the right a mirror under a red ceiling, from above."""

    def __init__(self):
        super().__init__(width=64, height=64, max_frames=4)

    def on_init(self):
        r = self.renderer
        self.cube = r.create_cube(1)
        self.surface = r.create_plane(4, 8, columns=4, rows=8)
        self.mirror = mge.Terrain(9, 9, origin=Vec3(0, 0, -4), app=self)
        self.mirror.set_look(pbr=True)
        self.mirror.set_layer(0, metallic=1, roughness=0)
        e = self.world.create()
        self.world.add(e, mge.Transform(position=Vec3(2, 2, 0)))
        self.world.add(e, ReflectionProbe(size=Vec3(4, 4.2, 10), blend=0))
        self.water = Water(wave_height=0, ripples=0, foam=0, reflection=0, color=Vec3(0, 0, 0),
                           absorption=Vec3(0.6931, 0, 0))
        r.set_camera(Mat4.look_at(Vec3(0, 10, 0), Vec3(0, 0, 0), Vec3(0, 0, -1)),
                     Mat4.perspective(2 * math.atan(0.4), 1.0, 0.1, 50))
        r.sky_enabled = False
        r.set_post(mge.PostSettings())
        r.set_lighting(Lighting(sun_intensity=0.0, sky_ambient=Vec3(1, 1, 1), ground_ambient=Vec3(1, 1, 1)))
        return True

    def on_render(self):
        r = self.renderer
        box = lambda at, size: Mat4.translate(Vec3(*at)) * Mat4.scale(Vec3(*size))
        r.draw_mesh(self.cube, box((-2, -1.5, 0), (4, 1, 12)), mge.Vec4(1, 1, 0, 1))
        r.draw_mesh(self.cube, box((0, 20.5, 0), (40, 1, 40)), mge.Vec4(1, 0, 0, 1))
        r.draw_terrain(self.mirror)
        r.draw_water(self.surface, self.water, self.time.elapsed, box((-2, 0, 0), (1, 1, 1)))


def test_drawing(tmp_path, monkeypatch):
    """In the captured pixels (needs a Vulkan device, e.g. lavapipe)."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("MGE_CAPTURE", f"3:{tmp_path}")
    app = PoolApp()
    if app.run() != 0:
        pytest.skip("no GPU")
    _, _, pixel = read_png(tmp_path / "frame_3.png")
    red, green, blue = pixel(28, 32)  # Half of the red light of the bottom arrives
    assert abs(red - 128) <= 4 and green >= 251 and blue <= 4
    assert pixel(40, 36) == (255, 0, 0)  # The ceiling, which only the probe can see
