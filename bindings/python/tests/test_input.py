import mge
import pytest


def test_input_actions_and_injection():
    class InputApp(mge.Application):
        def __init__(self):
            super().__init__(title="InputTest", headless=True, max_frames=3)
            self.set_manual_clock(1.0 / 60.0)

        def on_init(self):
            self.input.bind_action("jump", "Space")
            self.input.bind_axis("move_x", "A", "D")
            return True

        def on_update(self, dt):
            if self.time.frame_count == 1:
                assert not self.input.is_action_down("jump")
                self.input.inject_key("Space", True)
                assert self.input.is_action_down("jump")
                assert self.input.is_action_pressed("jump")

                self.input.inject_key("D", True)
                assert self.input.get_axis("move_x") == pytest.approx(1.0)
            elif self.time.frame_count == 2:
                self.input.inject_key("D", False)
                self.input.inject_key("A", True)
                assert self.input.get_axis("move_x") == pytest.approx(-1.0)

                self.input.inject_key("Space", False)
                assert not self.input.is_action_down("jump")
                assert self.input.is_action_released("jump")

    app = InputApp()
    exit_code = app.run()
    assert exit_code == 0


def run_headless(on_update, frames=4):
    """Calls on_update(input, frame) every frame."""

    class App(mge.Application):
        def on_update(self, dt):
            on_update(self.input, self.time.frame_count)

    app = App(headless=True, max_frames=frames)
    app.set_manual_clock(1.0 / 60.0)
    assert app.run() == 0


def test_every_key_by_enum_and_name():
    keys = [key for key in mge.Key if key != mge.Key.UNKNOWN]
    assert len(keys) == 63
    assert {mge.Key.F12, mge.Key.BACKSPACE, mge.Key.RIGHT_ALT, mge.Key.NUM0, mge.Key.Z} <= set(keys)

    inp = mge.Application(headless=True).input
    for key in keys:
        assert not inp.key_down(key)
        inp.inject_key(key, True)
        assert [k for k in keys if inp.key_down(k)] == [key]
        assert inp.key_down(key.name) and inp.key_down(key.name.lower())
        inp.inject_key(key, False)

    inp.inject_key("Left", True)  # The arrow, not the mouse button
    assert inp.key_down(mge.Key.LEFT) and not inp.mouse_down()
    for button, name, number in (
        (mge.MouseButton.LEFT, "MouseLeft", 0),
        (mge.MouseButton.MIDDLE, "mouse_middle", 1),
        (mge.MouseButton.RIGHT, "MouseRight", 2),
        (mge.MouseButton.X2, "MouseX2", 4),
    ):
        inp.inject_key(name, True)
        assert inp.mouse_down(button) and inp.mouse_down(number) and inp.key_down(button)
        inp.inject_key(button, False)
        assert not inp.mouse_down(button)

    for call in (inp.key_down, inp.key_pressed, inp.key_released):
        with pytest.raises(ValueError, match="Banana"):
            call("Banana")
    with pytest.raises(ValueError, match="Banana"):
        inp.bind_action("jump", "Banana")
    with pytest.raises(ValueError, match="Banana"):
        inp.bind_axis("x", "A", "Banana")
    with pytest.raises(ValueError):
        inp.mouse_down(5)


def test_injected_edges_last_one_frame():
    seen = []

    def update(inp, frame):
        if frame == 0:
            inp.bind_action("run", mge.Key.LEFT_SHIFT)
            inp.bind_axis("steer", mge.Key.LEFT, "Right")
        elif frame == 1:
            inp.inject_key("Shift", True)
            inp.inject_key("Right", True)
        elif frame == 3:
            inp.inject_key("Shift", False)
        seen.append(
            (
                inp.action_pressed("run"),
                inp.action_down("run"),
                inp.action_released("run"),
                inp.key_pressed(mge.Key.LEFT_SHIFT),
                inp.get_axis("steer"),
            )
        )

    run_headless(update, frames=5)
    assert seen == [
        (False, False, False, False, 0.0),
        (True, True, False, True, 1.0),
        (False, True, False, False, 1.0),
        (False, False, True, False, 1.0),
        (False, False, False, False, 1.0),
    ]


def test_injected_keys_drive_the_ui():
    clicked = []

    class Menu(mge.Application):
        def on_update(self, dt):
            self.input.inject_key("Down", self.time.frame_count == 1)
            self.input.inject_key("Enter", self.time.frame_count == 3)

        def on_render(self):
            with self.ui.frame(320, 200), self.ui.panel("menu"):
                if self.ui.button("Play"):
                    clicked.append(self.time.frame_count)

    app = Menu(headless=True, max_frames=5)
    app.set_manual_clock(1.0 / 60.0)
    assert app.run() == 0
    assert clicked == [3]


def test_gamepad_state_bindings_and_injection():
    class PadApp(mge.Application):
        def __init__(self):
            super().__init__(title="PadTest", headless=True, max_frames=3)
            self.set_manual_clock(1.0 / 60.0)
            self.checked = 0

        def on_init(self):
            self.input.bind_action("jump", "Space")
            self.input.bind_action_gamepad("jump", 1, "South")
            self.input.bind_axis("move_x", "A", "D")
            self.input.bind_axis_gamepad("move_x", 1, "LeftX")
            with pytest.raises(ValueError):
                self.input.bind_action_gamepad("jump", 1, "Banana")
            with pytest.raises(IndexError):
                self.input.gamepad_connected(4)
            return True

        def on_update(self, dt):
            inp = self.input
            if self.time.frame_count == 0:
                assert inp.gamepad_count == 0
                assert inp.last_device == "keyboard_mouse"
                inp.inject_gamepad(1, True, "Test Pad")
                assert inp.gamepad_connected(1)
                assert inp.gamepad_name(1) == "Test Pad"
                inp.inject_gamepad_button(1, "South", True)
                assert inp.gamepad_down(1, "South")
                assert inp.gamepad_pressed(1, "South")
                assert inp.is_action_pressed("jump")
                assert inp.last_device == "gamepad"
                assert inp.last_gamepad == 1
                inp.inject_gamepad_axis(1, "LeftX", 0.05)  # Drift
                assert inp.gamepad_axis(1, "LeftX") == 0.0
                inp.inject_gamepad_axis(1, "LeftX", -1.0)
                assert inp.get_axis("move_x") == pytest.approx(-1.0)
                stick = inp.gamepad_stick(1, True)
                assert stick.x == pytest.approx(-1.0)
                assert not inp.rumble(1, 0.5, 0.5, 100)  # No window
                self.checked += 1
            elif self.time.frame_count == 1:
                assert inp.gamepad_down(1, "South")
                assert not inp.gamepad_pressed(1, "South")  # Edges last one frame
                inp.inject_gamepad_button(1, "South", False)
                assert inp.gamepad_released(1, "South")
                assert inp.is_action_released("jump")
                inp.inject_gamepad(1, False)
                assert inp.gamepad_count == 0
                self.checked += 1

    app = PadApp()
    assert app.run() == 0
    assert app.checked == 2
