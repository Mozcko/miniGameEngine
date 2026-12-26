"""Views (#528): split screen, minimaps and mirrors."""

import math

import mge
import pytest
from test_render_setup import HeadlessApp, one_colour_png, read_png


def test_views_without_a_gpu():
    app = HeadlessApp()
    view = mge.View()
    assert view.target is None and view.rect == mge.Vec4(0, 0, 1, 1)
    assert view.layers == 0xFFFFFFFF and view.sky and view.shadows and not view.mirrored
    view.set_split(2, 1)
    assert view.rect == mge.Vec4(0.5, 0, 0.5, 1)
    view.set_split(2, 1, rows=True)
    assert view.rect == mge.Vec4(0, 0.5, 1, 0.5)

    front = (mge.Vec3(0, 1, 0), mge.Vec3(1, 0, 0), mge.Vec3(0, 1, 0))
    assert not view.set_mirror(mge.Vec3(0, 1, -3), *front) and not view.mirrored
    assert view.set_mirror(mge.Vec3(0.4, 1.5, 3), *front, far=50) and view.mirrored

    with pytest.raises(KeyError):
        view.set_entity(app, app.world.create())
    with pytest.raises(ValueError):
        mge.Texture2D.create_render(0, 4)
    texture = mge.Texture2D.create_render(32, 16, app=app)
    assert not texture.is_alive and (texture.width, texture.height) == (32, 16)
    app.renderer.add_view(mge.View(target=texture))  # Nothing to draw into
    app.renderer.draw_layers = 2
    assert app.renderer.draw_layers == 2


class ViewsApp(mge.Application):
    """A red cube left and a green one right, for two players, and a map in the corner."""

    def __init__(self):
        super().__init__(width=128, height=64, modules=mge.ModuleFlags.PLATFORM.value | mge.ModuleFlags.GPU.value,
                         max_frames=4)
        self.set_manual_clock()

    def on_init(self):
        r = self.renderer
        self.cube = r.create_cube(1.0)
        self.map = mge.Texture2D.create_render(32, 32, mipmaps=True)
        plain = mge.Texture2D.create_solid(1, 1, mge.Vec4(1, 1, 1, 1))
        with pytest.raises(ValueError):
            r.add_view(mge.View(target=plain))
        r.sky_enabled = False
        r.set_lighting(mge.Lighting(sky_ambient=mge.Vec3(1, 1, 1), ground_ambient=mge.Vec3(1, 1, 1),
                                    fog_color=mge.Vec3(0, 0, 0), sun_intensity=0))
        return True

    def look(self, view, x):
        width, height = view.size(self)
        assert (width, height) == ((64, 64) if view.target is None else (32, 32))
        view.view = mge.Mat4.look_at(mge.Vec3(x, 0, 3), mge.Vec3(x, 0, 0), mge.Vec3(0, 1, 0))
        view.proj = mge.Mat4.perspective(math.radians(60), width / height, 0.1, 50)
        self.renderer.add_view(view)

    def on_render(self):
        r = self.renderer
        r.draw_mesh(self.cube, mge.Transform(position=mge.Vec3(-5, 0, 0)), mge.Vec4(1, 0, 0, 1))
        r.draw_mesh(self.cube, mge.Transform(position=mge.Vec3(5, 0, 0)), mge.Vec4(0, 1, 0, 1))
        r.draw_layers = 2
        r.draw_mesh(self.cube, mge.Transform(position=mge.Vec3(4.5, 0.5, 1)), mge.Vec4(0, 0, 1, 1))
        for player, x in enumerate((-5, 5)):
            view = mge.View(layers=1)
            view.set_split(2, player)
            self.look(view, x)
        self.look(mge.View(target=self.map), 5)
        r.draw_image(self.map, 48, 0, 32, 32)

    def on_shutdown(self):
        self.cube.destroy()
        self.map.destroy()


def test_views_on_the_gpu(tmp_path, monkeypatch):
    """Two players and a map in the captured pixels (needs a Vulkan device, e.g. lavapipe)."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("MGE_CAPTURE", f"3:{tmp_path}")
    if ViewsApp().run() != 0:
        pytest.skip("no GPU")
    width, height, pixel = read_png(tmp_path / "frame_3.png")
    assert (width, height) == (128, 64)
    assert pixel(32, 40) == (255, 0, 0) and pixel(96, 40) == (0, 255, 0)
    assert pixel(4, 60) == (0, 0, 0)
    # The map: the blue cube of layer 2 in its upper left part, the green one below on the right
    assert pixel(59, 11) == (0, 0, 255)
    assert pixel(68, 18) == (0, 255, 0)
    assert pixel(50, 30) == (0, 0, 0)
