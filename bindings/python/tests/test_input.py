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
