"""Video files (#532); mirrors tests/c/test_c_video.c."""

import mge
import pytest


def test_play_jump_and_end() -> None:
    class Cinema(mge.Application):
        def __init__(self) -> None:
            super().__init__(headless=True)
            self.video: mge.Video | None = None
            self.pictures = 0
            self.done = False

        def on_init(self) -> bool:
            with pytest.raises(mge.EngineError):
                mge.Video.open("videos/missing.mpg")
            self.video = video = mge.Video.open("videos/race.mpg", paused=True, volume=0.5)
            assert video.size == (320, 180) and video.frame_rate == 30 and video.pixel_aspect == 1
            assert video.has_audio and 5 < video.seconds < 15
            assert video.volume == 0.5 and not video.playing and not video.ended and not video.loop
            video.play()
            return True

        def on_update(self, dt: float) -> None:
            video = self.video
            assert video is not None
            if video.update(0.001):
                self.pictures += 1
            if self.pictures < 3 and not video.ended:
                return
            assert self.pictures == 3
            assert len(video.pixels) == 320 * 180 * 4 and video.pixels[3] == 255
            assert video.texture is None  # Headless there is none
            video.pause()
            now = video.time
            video.update(1.0)
            assert video.time == now > 0
            video.seek(3.0)
            assert video.time == 3.0
            video.play()
            for _ in range(200):
                video.update(0.1)
            assert video.ended
            video.loop = True
            video.play()
            assert video.time == 0
            for _ in range(200):
                video.update(0.1)
            assert video.playing
            self.done = True
            self.request_stop()

    app = Cinema()
    assert app.run() == 0
    assert app.done
    # It outlives the app, but there is nothing left
    assert app.video is not None
    assert app.video.ended and not app.video.update(0.1) and app.video.pixels == b""


def test_texture(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("SDL_AUDIODRIVER", "dummy")

    class Cinema(mge.Application):
        def __init__(self) -> None:
            super().__init__(width=320, height=180, max_frames=600)
            self.drawn = 0

        def on_init(self) -> bool:
            self.video = mge.Video.open("videos/race.mpg", silent=True)
            return True

        def on_update(self, dt: float) -> None:
            self.video.update(dt)
            if self.drawn == 3:
                self.request_stop()

        def on_render(self) -> None:
            texture = self.video.texture
            if texture is not None:
                assert (texture.width, texture.height) == (320, 180)
                self.renderer.draw_image(texture, 0, 0, 320, 180)
                self.drawn += 1

    app = Cinema()
    if app.run() != 0:
        pytest.skip("No GPU")
    assert app.drawn == 3
    assert app.video.texture is None
