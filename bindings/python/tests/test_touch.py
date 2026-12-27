"""Fingers, gestures and controls on the screen (#536); mirrors tests/c/test_c_touch.c."""

import mge


def test_fingers_gestures_and_controls() -> None:
    class Fingers(mge.Application):
        def __init__(self) -> None:
            super().__init__(headless=True)
            self.frame = 0
            self.stick = (0.0, 0.0)
            self.jump = None
            self.done = False

        def on_init(self) -> bool:
            settings = self.input.gesture_settings
            assert abs(settings.tap_seconds - 0.3) < 1e-6 and settings.swipe_distance == 50
            settings.tap_seconds = settings.swipe_seconds = 10  # However slow this machine is
            settings.long_press_seconds = 20
            self.input.set_mouse_touch(True)  # Nothing happens without a window
            return True

        def on_update(self, dt: float) -> None:
            self.frame += 1
            i = self.input
            if self.frame == 1:
                assert i.touches == [] and i.gestures == []
                i.bind_action("Jump", "Space")
                i.bind_action_gamepad("Jump", 0, "South")
                assert (i.action_label("Jump"), i.action_label("Fly")) == ("Space", "Fly")
                i.inject_touch(1, 500, 100)
                (touch,) = i.touches
                assert (touch.id, touch.position, touch.began, touch.ended) == (1, (500, 100), True, False)
                assert i.last_device == "touch"
                i.inject_touch(1, 500, 100, down=False)
            elif self.frame == 2:
                (tap,) = i.gestures
                assert (tap.type, tap.taps, tap.position) == (mge.GestureType.TAP, 1, (500, 100))
                i.inject_touch(2, 100, 300)
                i.inject_touch(3, 740, 540)
            elif self.frame == 3:
                assert self.jump and self.jump.down
                i.inject_touch(2, 300, 300)
                i.inject_touch(4, 500, 100)
                assert [self.ui.wants_touch(t) for t in i.touches] == [True, True, False]
            elif self.frame == 4:
                assert self.stick[0] > 0.99 and self.jump.down and not self.jump.pressed
                transform = i.touch_transform
                assert (transform.fingers, transform.scale, transform.rotation) == (1, 1, 0)
                i.inject_touch(4, 500, 300)
                i.inject_touch(4, 500, 300, down=False)
            else:
                (swipe,) = i.gestures
                assert swipe.type == mge.GestureType.SWIPE and swipe.direction == (0, 1)
                assert swipe.velocity[1] > 0
                self.done = True
                self.request_stop()

        def on_render(self) -> None:
            self.ui.begin(800, 600)
            self.stick = self.ui.touch_stick("move", 0, 100, 400, 500)
            self.jump = self.ui.touch_button("A", 700, 500, 80, 80)
            with self.ui.panel("help", 100, 40):
                self.ui.action_glyph("Jump")
            self.ui.draw_action_glyph("Jump", 400, 300, 64, alpha=0.5)
            self.ui.end()

    app = Fingers()
    assert app.run() == 0
    assert app.done
