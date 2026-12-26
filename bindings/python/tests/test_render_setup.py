"""Rendering setup (#383): lights, shadows, sky, post-processing, textures and asset packs."""

import math
import struct
import zlib

import mge
import pytest


def write_pack(path, name, data):
    """One-file asset pack, as `mge pack` writes it: magic, count, {path, offset, size}, data."""
    encoded = name.encode()
    header = b"MGEPAK\x01\x00" + struct.pack("<I", 1) + struct.pack("<I", len(encoded)) + encoded
    offset = len(header) + 16
    path.write_bytes(header + struct.pack("<QQ", offset, len(data)) + data)


def read_png(path):
    """(width, height, pixel(x, y) -> (r, g, b)) of an RGBA8 PNG."""
    data = path.read_bytes()
    pos, packed, width, height = 8, b"", 0, 0
    while pos < len(data):
        size, kind = struct.unpack(">I4s", data[pos : pos + 8])
        body = data[pos + 8 : pos + 8 + size]
        if kind == b"IHDR":
            width, height = struct.unpack(">II", body[:8])
        elif kind == b"IDAT":
            packed += body
        pos += 12 + size
    raw = zlib.decompress(packed)
    stride = width * 4
    rows = [bytes(stride)]
    for y in range(height):
        start = y * (stride + 1)
        kind, src, up = raw[start], raw[start + 1 : start + 1 + stride], rows[-1]
        row = bytearray(stride)
        for i, value in enumerate(src):
            a = row[i - 4] if i >= 4 else 0
            b = up[i]
            c = up[i - 4] if i >= 4 else 0
            p = a + b - c
            nearest = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
            row[i] = (value + (0, a, b, (a + b) // 2, nearest)[kind]) & 255
        rows.append(bytes(row))
    return width, height, lambda x, y: tuple(rows[y + 1][x * 4 : x * 4 + 3])


def test_light_components():
    world = mge.World()
    e = world.create()
    light = mge.PointLight()
    assert light.enabled and not light.cast_shadow and light.range == pytest.approx(6.0)
    world.add(e, mge.PointLight(color=mge.Vec3(1, 0, 0), intensity=2.5, range=3.0, cast_shadow=True))
    got = world.get(e, mge.PointLight)
    assert (got.color.x, got.color.y, got.intensity, got.range) == (1.0, 0.0, 2.5, 3.0)
    assert got.cast_shadow
    got.intensity = 1.0  # A reference to the component
    assert world.get(e, mge.PointLight).intensity == 1.0

    assert not world.has(e, mge.SpotLight)
    with pytest.raises(KeyError, match="SpotLight"):
        world.get(e, mge.SpotLight)
    world.add(e, mge.SpotLight(inner_angle=10, outer_angle=15))
    assert world.get(e, mge.SpotLight).outer_angle == 15.0
    assert [item[0] for item in world.each(mge.PointLight, mge.SpotLight)] == [e]
    world.remove(e, mge.PointLight)
    assert not world.has(e, mge.PointLight) and world.has(e, mge.SpotLight)


def test_lights_are_saved_in_scenes():
    world = mge.World()
    e = world.create()
    world.add(e, mge.SpotLight(color=mge.Vec3(0, 1, 0), range=9.0, outer_angle=42.0))
    text = world.scene_to_json()
    world.destroy(e)
    (loaded,) = world.scene_from_json(text)
    light = world.get(loaded, mge.SpotLight)
    assert light.color.y == 1.0 and light.range == 9.0 and light.outer_angle == 42.0


def test_settings_defaults():
    shadows = mge.ShadowSettings()
    assert shadows.enabled and shadows.resolution == 2048 and shadows.cascade_count == 3
    post = mge.PostSettings()
    assert not post.bloom and post.tonemap == mge.Tonemap.NONE and post.render_scale == 1.0
    post.saturation = 0.5
    assert post.saturation == 0.5 and post.contrast == 1.0
    modern = mge.PostSettings.modern()
    assert modern.bloom and modern.tonemap == mge.Tonemap.ACES
    assert modern.antialiasing == mge.Antialiasing.FXAA


class HeadlessApp(mge.Application):
    def __init__(self, frames=1):
        super().__init__(headless=True, max_frames=frames)
        self.set_manual_clock(1.0 / 60.0)


def test_sky_and_lighting():
    app = HeadlessApp(frames=60)
    r = app.renderer
    assert r.sky_enabled and not r.auto_lighting and r.day_length == 0.0
    r.set_lighting(mge.Lighting(sun_dir=mge.Vec3(0, -2, 0), sun_intensity=0.5, fog_density=0.01))
    used = r.get_lighting()
    assert used.sun_intensity == pytest.approx(0.5) and used.sun_dir.y == pytest.approx(-1.0)
    assert used.fog_density == pytest.approx(0.01)

    r.time_of_day = 12.0
    r.auto_lighting = True
    noon = r.get_lighting().sun_intensity
    r.time_of_day = 0.0
    assert r.get_lighting().sun_intensity < noon

    r.time_of_day = 23.0
    r.advance_time(1.5)  # Hours, wrapping at midnight
    assert r.time_of_day == pytest.approx(0.5, abs=1e-3)

    # One game hour per second, advanced every frame
    r.day_length = 24.0
    r.sky_enabled = False
    r.set_shadows(mge.ShadowSettings())  # Headless: accepted, nothing to draw
    r.set_shadows(None)
    r.set_gpu_driven(True)
    r.set_gpu_driven(False)
    r.set_post(mge.PostSettings.modern())
    film = mge.PostSettings(antialiasing=mge.Antialiasing.TAA, motion_blur=0.5)
    assert film.motion_blur == 0.5 and mge.PostSettings().motion_blur == 0.0
    r.set_post(film)
    r.reset_history()
    r.set_post(None)
    assert app.run() == 0
    assert r.time_of_day == pytest.approx(1.5, abs=0.05)


def test_asset_packs(tmp_path):
    pack = tmp_path / "assets.pak"
    write_pack(pack, "text/python_pack.txt", b"hello")
    assert not mge.asset_exists("text/python_pack.txt")
    with pytest.raises(mge.EngineError):
        mge.mount_asset_pack(str(tmp_path / "missing.pak"))
    mge.mount_asset_pack(str(pack))
    try:
        assert mge.asset_exists("text/python_pack.txt")
    finally:
        mge.unmount_asset_packs()
    assert not mge.asset_exists("text/python_pack.txt")


def test_texture_loads_without_a_gpu_fail():
    app = HeadlessApp()
    with pytest.raises(mge.EngineError):
        mge.Texture2D.load("textures/missing.png", app)
    texture = mge.Texture2D.load_async("textures/missing.png", app)
    assert texture.state == mge.AssetState.FAILED and not texture.is_alive
    app.renderer.draw_image(texture, 0, 0, 1, 1)  # A failed load draws nothing
    progress = app.assets_progress
    assert (progress.requested, progress.completed, progress.failed) == (1, 1, 1)
    app.finish_assets()
    app.reset_assets_progress()
    assert app.assets_progress.requested == 0 and app.assets_progress.fraction == 1.0


class SceneApp(mge.Application):
    """A red cube on a floor, seen from above; writes frame 2 to a PNG."""

    def __init__(self, shadows, png):
        super().__init__(width=96, height=96, modules=mge.ModuleFlags.PLATFORM.value | mge.ModuleFlags.GPU.value,
                         max_frames=3)
        self.set_manual_clock()
        self.shadows = shadows
        self.png = png

    def on_init(self):
        r = self.renderer
        self.cube = r.create_cube(1.0)
        self.floor = r.create_plane(10, 10)
        r.set_camera(
            mge.Mat4.look_at(mge.Vec3(0, 6, 0.01), mge.Vec3(0, 0, 0), mge.Vec3(0, 1, 0)),
            mge.Mat4.perspective(math.radians(45), 1.0, 0.1, 50),
        )
        r.set_lighting(mge.Lighting(sun_dir=mge.Vec3(1, -1, 0)))
        r.sky_enabled = False
        r.set_shadows(mge.ShadowSettings(resolution=1024) if self.shadows else None)
        r.set_post(mge.PostSettings())
        self.good = mge.Texture2D.load_async(self.png)
        self.bad = mge.Texture2D.load_async("textures/missing.png")
        self.dropped = mge.Texture2D.load_async(self.png)
        self.dropped = None  # Collected while loading
        self.states = [self.good.state, self.bad.state]
        self.finish_assets()
        self.states += [self.good.state, self.bad.state]
        return True

    def on_render(self):
        r = self.renderer
        r.draw_mesh(self.floor, mge.Mat4.identity())
        r.draw_mesh(self.cube, mge.Transform(position=mge.Vec3(0, 0.5, 0)), mge.Vec4(1, 0, 0, 1))
        r.draw_mesh(self.cube, mge.Transform(position=mge.Vec3(-1.6, 0.5, 0)), texture=self.good)
        r.draw_rect(0, 0, 8, 8, mge.Vec4(0, 1, 0, 1))  # 2D, over the scene

    def on_shutdown(self):
        self.cube.destroy()
        self.floor.destroy()
        self.good.destroy()


def one_colour_png(path, rgba):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(b"\0" + bytes(rgba)))
        + chunk(b"IEND", b"")
    )


def test_decal_component():
    world = mge.World()
    at = mge.decal_transform(mge.Vec3(1, 2, 3), mge.Vec3(0, 1, 0))
    assert at.position.y == 2.0
    e = world.create()
    world.add(e, at)
    world.add(e, mge.Decal("hole", size=mge.Vec3(0.1, 0.1, 0.2), order=2, lifetime=30.0))
    decal = world.get(e, mge.Decal)
    assert (decal.material, decal.order, decal.lifetime, decal.enabled) == ("hole", 2, 30.0, True)
    decal.color = mge.Vec4(1, 0, 0, 0.5)
    assert world.get(e, mge.Decal).color.w == 0.5
    world.remove(e, mge.Decal)
    assert not world.has(e, mge.Decal)


class DecalApp(mge.Application):
    """A white floor from above with a decal, and one that is gone after a frame."""

    def __init__(self, **options):
        super().__init__(width=64, height=64, max_frames=8, **options)
        self.set_manual_clock()

    def on_init(self):
        self.floor = self.renderer.create_plane(8, 8)
        self.renderer.set_camera(
            mge.Mat4.look_at(mge.Vec3(0, 10, 0), mge.Vec3(0, 0, 0), mge.Vec3(0, 0, -1)),
            mge.Mat4.perspective(2 * math.atan(0.4), 1.0, 0.1, 50),
        )
        red_green = mge.Texture2D.create_rgba(2, 1, bytes((255, 0, 0, 255, 0, 255, 0, 255)))
        self.renderer.set_decal_material("sign", mge.DecalMaterial(albedo=red_green, normal_scale=0.5))
        self.renderer.set_decal_material("paint", mge.DecalMaterial())
        self.renderer.sky_enabled = False
        self.renderer.set_lighting(mge.Lighting(sun_intensity=0.0, sky_ambient=mge.Vec3(1, 1, 1)))
        self.sign = self.place(mge.Decal("sign", size=mge.Vec3(4, 4, 1)))
        self.brief = self.place(mge.Decal("paint", size=mge.Vec3(8, 8, 1), order=1, lifetime=0.05))
        return True

    def place(self, decal):
        e = self.world.create()
        self.world.add(e, mge.decal_transform(mge.Vec3(0, 0, 0), mge.Vec3(0, 1, 0)))
        self.world.add(e, decal)
        return e

    def on_render(self):
        if self.floor.is_alive:
            self.renderer.draw_mesh(self.floor, mge.Mat4.identity())


def test_decals_end_without_a_gpu():
    app = DecalApp(headless=True)
    assert app.run() == 0
    assert app.world.has(app.sign, mge.Decal) and not app.world.has(app.brief, mge.Decal)


def test_decals_on_the_gpu(tmp_path, monkeypatch):
    """A decal in the captured pixels (needs a Vulkan device, e.g. lavapipe)."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("MGE_CAPTURE", f"7:{tmp_path}")
    if DecalApp().run() != 0:
        pytest.skip("no GPU")
    _, _, pixel = read_png(tmp_path / "frame_7.png")
    assert pixel(18, 32) == (255, 0, 0) and pixel(46, 32) == (0, 255, 0)
    assert pixel(8, 32) == (255, 255, 255)


def test_scene_on_the_gpu(tmp_path, monkeypatch):
    """Tint, textures and shadows in the captured pixels (needs a Vulkan device, e.g. lavapipe)."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    png = tmp_path / "blue.png"
    one_colour_png(png, (0, 0, 255, 255))
    pictures = {}
    for shadows in (False, True):
        out = tmp_path / f"shadows_{shadows}"
        monkeypatch.setenv("MGE_CAPTURE", f"2:{out}")
        app = SceneApp(shadows, str(png))
        if app.run() != 0:
            pytest.skip("no GPU")
        states = mge.AssetState
        assert app.states == [states.LOADING, states.LOADING, states.READY, states.FAILED]
        progress = app.assets_progress
        assert (progress.requested, progress.completed, progress.failed) == (3, 3, 2)
        width, height, pictures[shadows] = read_png(out / "frame_2.png")
        assert (width, height) == (96, 96)

    red = pictures[False](48, 48)
    assert red[0] > 80 and red[1] < 10 and red[2] < 10
    blue = pictures[False](16, 48)
    assert blue[2] > 80 and blue[0] < 10 and blue[1] < 10
    assert pictures[False](4, 4) == (0, 255, 0)
    # The sun shines towards +X: the floor right of the cube is in its shadow, the front of it isn't
    lit, shadowed = pictures[False](66, 48), pictures[True](66, 48)
    assert sum(shadowed) < 0.6 * sum(lit)
    assert abs(sum(pictures[True](48, 80)) - sum(pictures[False](48, 80))) < 12
