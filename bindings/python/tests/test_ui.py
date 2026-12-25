"""The immediate-mode UI (#383), driven headless with an injected gamepad."""

import mge
import pytest


class Menu(mge.Application):
    """One panel; `script` maps frames to the gamepad button pressed in them."""

    script = {}

    def on_init(self):
        self.input.inject_gamepad(0, True, "Pad")
        self.sound, self.volume, self.name = False, 0.5, "Ana"
        self.played = 0

    def on_update(self, dt):
        frame = self.time.frame_count
        for button in ("DpadDown", "DpadRight", "South", "East"):
            self.input.inject_gamepad_button(0, button, self.script.get(frame) == button)


def test_widgets():
    class Game(Menu):
        script = {2: "DpadDown", 4: "South", 6: "DpadDown", 8: "South", 10: "DpadDown", 12: "DpadRight", 14: "East"}
        back_at = 0

        def on_render(self):
            ui = self.ui
            ui.begin(320, 240)
            ui.begin_panel("menu", width=200, anchor=mge.Anchor.CENTER)
            ui.label("Main menu")
            if ui.button("Play"):
                self.played += 1
            self.sound = ui.toggle("Sound", self.sound)
            self.volume = ui.slider("Volume", self.volume, 0, 1, step=0.25)
            ui.begin_row()
            ui.progress_bar(0.5, "50%")
            ui.end_layout()
            ui.spacer(4)
            ui.end_panel()
            ui.end()
            if ui.back_pressed:
                self.back_at = self.time.frame_count

    app = Game(headless=True, max_frames=20)
    assert app.run() == 0
    assert app.played == 1
    assert app.sound is True
    assert app.volume == 0.75
    assert app.back_at == 14
    assert app.ui.command_count > 4
    assert not app.ui.wants_mouse and not app.ui.wants_text_input


def test_context_managers_and_text():
    class Game(Menu):
        script = {2: "DpadDown"}
        focused = False

        def on_render(self):
            if self.time.frame_count == 5:
                self.input.inject_text(" María")
            with self.ui.frame(320, 240):
                with self.ui.panel("form", 200, 0, mge.Anchor.TOP_LEFT, 10, 20):
                    with self.ui.row():
                        self.ui.label("Name")
                        with self.ui.column():
                            self.name = self.ui.text_field("name", self.name, max_length=8)
            self.focused = self.focused or self.ui.wants_text_input

    app = Game(headless=True, max_frames=8)
    assert app.run() == 0
    assert app.focused
    assert app.name == "Ana Marí"  # 8 characters


def test_misuse_raises():
    class Game(mge.Application):
        def on_render(self):
            ui = self.ui
            with pytest.raises(mge.EngineError, match="between"):
                ui.button("Outside")
            with pytest.raises(mge.EngineError, match="screen size"):
                ui.begin()  # No window
            ui.begin(320, 240)
            with pytest.raises(mge.EngineError, match="still open"):
                ui.begin(320, 240)
            ui.begin_panel("a")
            with pytest.raises(mge.EngineError, match="end_panel"):
                ui.end()
            with pytest.raises(mge.EngineError, match="end_panel"):
                ui.end_layout()
            ui.end_panel()
            ui.end()

            # An exception leaves through `with` and closes what was open inside
            with pytest.raises(KeyError):
                with ui.frame(320, 240):
                    with ui.panel("b"):
                        ui.begin_row()
                        raise KeyError("game")
            ui.begin(320, 240)  # Left open: closed when on_render ends
            ui.begin_panel("c")

    app = Game(headless=True, max_frames=3)
    assert app.run() == 0
    with pytest.raises(ValueError):
        app.ui.scale = 0
    app.ui.scale = 2
    assert app.ui.scale == 2.0
