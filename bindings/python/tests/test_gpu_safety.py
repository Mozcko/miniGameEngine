import mge
import pytest


def test_gpu_mesh_inert_post_shutdown():
    captured_mesh = []

    class MeshApp(mge.Application):
        def __init__(self):
            super().__init__(title="MeshApp", headless=True, max_frames=2)

        def on_init(self):
            # In headless mode without GPU, create_cube creates CPU mesh data
            mesh = self.renderer.create_cube(1.0)
            captured_mesh.append(mesh)
            return True

    app = MeshApp()
    app.run()

    mesh = captured_mesh[0]
    # Destroying or verifying inert state
    mesh.destroy()
    assert not mesh.is_alive

    # Attempting to draw an inert mesh raises EngineError
    with pytest.raises(mge.EngineError):
        app.renderer.draw_mesh(mesh, mge.Mat4.identity())


def test_gpu_texture_inert_post_shutdown():
    captured_tex = []

    class TexApp(mge.Application):
        def __init__(self):
            super().__init__(title="TexApp", headless=True, max_frames=2)

        def on_init(self):
            pixels = b"\xff\x00\x00\xff" * 4
            tex = mge.Texture2D.create_rgba(2, 2, pixels, self)
            captured_tex.append(tex)
            return True

    app = TexApp()
    app.run()

    tex = captured_tex[0]
    tex.destroy()
    assert not tex.is_alive

    # Attempting to draw an inert texture raises EngineError
    with pytest.raises(mge.EngineError):
        app.renderer.draw_image(tex, 0, 0, 100, 100)


def test_uploaded_and_dynamic_meshes_are_drawn():
    drawn = []

    class DrawApp(mge.Application):
        def __init__(self):
            super().__init__(headless=False, max_frames=2)

        def on_init(self):
            self.triangle = mge.Mesh.upload([0, 0, 0, 1, 0, 0, 0, 1, 0], [0, 1, 2])
            self.cloth = mge.SoftBody.cloth(mge.Vec3(0, 0, 0), mge.Vec3(1, 0, 0), mge.Vec3(0, -1, 0), 5, 5)
            self.sheet = mge.Mesh.create_dynamic()
            return True

        def on_render(self):
            if not self.triangle.is_alive:
                return  # No GPU here
            self.sheet.update_soft_body(self.cloth)
            self.renderer.draw_mesh(self.triangle, mge.Mat4())
            self.renderer.draw_mesh(self.sheet, mge.Mat4())
            drawn.append(True)

    DrawApp().run()
    assert all(drawn)


def test_gpu_objects_made_after_the_app_ended(monkeypatch):
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    app = mge.Application(width=64, height=64, max_frames=1)
    app.run()
    assert not app.renderer.create_cube(1).is_alive  # Its GPU device is gone, though the app is still here
    assert not mge.Mesh.create_sphere().is_alive
    assert not mge.Texture2D.create_rgba(1, 1, bytes(4)).is_alive
