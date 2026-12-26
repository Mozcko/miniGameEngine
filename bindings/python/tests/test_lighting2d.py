"""Sprites and 2D lights (#529)"""

import math

import pytest

import mge
from mge import Camera2D, Light2D, Lighting2D, Texture2D, Vec2, Vec3, Vec4
from test_render_setup import read_png

WHITE = Vec3(1, 1, 1)


def test_light_and_shadows():
    lighting = Lighting2D(ambient=Vec3(0, 0.1, 0), depth=0)
    lamp = Light2D(color=WHITE, range=100, height=0, softness=0)
    assert lamp.casts_shadow and lamp.outer_angle == 180
    lighting.add_light(lamp, Vec2(40, 40))
    lighting.add_occluder([Vec2(60, 0), Vec2(60, 45)], closed=False)
    lighting.add_tiles([[True, False, True]], tile_size=Vec2(10, 10), origin=Vec2(30, 70))
    lighting.build(Vec2(0, 0), Vec2(200, 100))
    lit = lighting.light_at(Vec2(44, 90))
    assert lit.x == pytest.approx(0.558, abs=0.01) and lit.y == pytest.approx(lit.x + 0.1, abs=0.01)
    assert lighting.light_at(Vec2(34, 90)).x == 0  # Behind the first tile
    assert lighting.light_at(Vec2(90, 40)).x == 0  # Behind the line

    lighting.clear()
    lamp.inner_angle, lamp.outer_angle = 30, 40
    lighting.add_light(lamp, Vec2(100, 50), direction=math.pi)
    lighting.build(Vec2(0, 0), Vec2(200, 100))
    assert lighting.light_at(Vec2(50, 50)).x == pytest.approx(0.5625, abs=0.01)
    assert lighting.light_at(Vec2(150, 50)).x == 0
    with pytest.raises(ValueError):
        lighting.add_occluder([Vec2(0, 0)])


class LitApp(mge.Application):
    def __init__(self, **config):
        super().__init__(width=64, height=64, max_frames=4, **config)
        self.is_headless = config.get("headless", False)

    def on_init(self):
        self.lighting = Lighting2D(ambient=Vec3(0.2, 0.2, 0.2))
        self.camera = Camera2D(64, 64)
        self.camera.position = Vec2(1032, 32)
        if self.is_headless:
            return True
        ramp = bytes(v for _ in range(8) for x in range(8) for v in (x * 32, x * 32, x * 32, 255))
        self.white = Texture2D.create_solid(8, 8, Vec4(1, 1, 1, 1))
        self.slope = Texture2D.create_normal_map(8, 8, ramp, strength=8)  # Rises to the right
        with pytest.raises(ValueError):
            Texture2D.create_normal_map(8, 8, b"123")
        return True

    def on_render(self):
        r = self.renderer
        self.lighting.clear()
        self.lighting.add_light(Light2D(color=WHITE * 0.5, range=1000, height=20), Vec2(1032, 32))
        r.set_lighting_2d(self.lighting, self.camera)
        r.draw_rect(0, 0, 64, 64, Vec4(1, 1, 1, 1))
        if self.is_headless:
            return
        for x in (12, 52):
            r.draw_sprite(self.white, Vec2(x, 32), Vec2(16, 16), normal_map=self.slope)
        r.set_lit(False)
        r.draw_rect(0, 0, 8, 8, Vec4(1, 1, 1, 1))


def test_headless():
    assert LitApp(headless=True).run() == 0


def test_drawing(tmp_path, monkeypatch):
    """In the captured pixels (needs a Vulkan device, e.g. lavapipe)."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("MGE_CAPTURE", f"3:{tmp_path}")
    if LitApp().run() != 0:
        pytest.skip("no GPU")
    _, _, pixel = read_png(tmp_path / "frame_3.png")
    assert abs(pixel(32, 32)[0] - 178) <= 3  # 0.2 + 0.5
    assert abs(pixel(12, 32)[0] - 51) <= 6  # Its slope looks away from the light
    assert abs(pixel(52, 32)[0] - 178) <= 6  # And this one to it
    assert pixel(3, 3)[0] == 255
