"""Colour vision, contrast, size of the text and subtitles (#535); mirrors tests/c/test_c_accessibility.c."""

import mge
import pytest

TRACK = "1\n00:00:01,000 --> 00:00:02,000\nANA: Hello\n\n2\n00:00:03,000 --> 00:00:04,000\n[Thunder]\n"


def test_colours() -> None:
    assert mge.contrast_ratio((1, 1, 1), (0, 0, 0)) == pytest.approx(21, abs=0.01)
    grey = mge.apply_color_vision(mge.ColorVision(mge.ColorDeficiency.ACHROMAT, simulate=True), (0.9, 0.5, 0.1))
    assert grey[0] == pytest.approx(grey[2], abs=0.01)


def test_tracks() -> None:
    track = mge.SubtitleTrack.parse(TRACK)
    assert [(c.speaker, c.text, c.caption, c.start) for c in track.cues] == [
        ("ANA", "Hello", False, 1),
        ("", "Thunder", True, 3),
    ]
    with pytest.raises(mge.EngineError):
        mge.SubtitleTrack.parse("no subtitles")
    with pytest.raises(mge.EngineError):
        mge.SubtitleTrack.load("missing.srt")


def test_subtitles() -> None:
    class Talk(mge.Application):
        def __init__(self) -> None:
            super().__init__(headless=True)
            self.frame = 0
            self.commands = 0
            self.done = False

        def on_update(self, dt: float) -> None:
            self.frame += 1
            s = self.subtitles
            if self.frame == 1:
                self.set_color_vision(mge.ColorVision(mge.ColorDeficiency.DEUTAN))
                self.set_color_vision(None)
                self.ui.text_scale = 2
                assert self.ui.text_scale == 2
                self.ui.set_high_contrast(True)
                assert s.settings.enabled and s.settings.lines == 2
                s.settings.captions = False
                s.say("Ana", "Hello", 60)
                s.say("", "Later", delay=60)
                s.caption("Door creaks")
            elif self.frame == 2:
                (cue,) = s.visible  # Captions are off
                assert (cue.speaker, cue.text, cue.caption) == ("Ana", "Hello", False)
                s.set_speaker_color("Ana", (1, 0.5, 0))
            else:
                assert self.commands > 0  # Drawn
                s.clear()
                assert s.visible == []
                s.follow(mge.SubtitleTrack.parse(TRACK), 1.5)  # Kept, also without a name
                assert [c.text for c in s.visible] == ["Hello"]
                s.follow(None)
                assert s.visible == []
                self.done = True
                self.request_stop()

        def on_render(self) -> None:
            self.ui.begin(800, 600)
            self.subtitles.draw()
            self.ui.end()
            self.commands = self.commands or self.ui.command_count

    app = Talk()
    assert app.run() == 0
    assert app.done
