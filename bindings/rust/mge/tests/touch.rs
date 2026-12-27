//! Fingers, gestures and controls on the screen (mirrors tests/c/test_c_touch.c)
use mge::touch::{self, GestureType, TouchButton};
use mge::{App, Config, Game, InputDevice};
use std::cell::Cell;
use std::rc::Rc;

#[derive(Default)]
struct Fingers {
    frame: i32,
    stick: (f32, f32),
    jump: TouchButton,
    done: Rc<Cell<bool>>,
}

impl Game for Fingers {
    fn init(&mut self, app: &mut App) -> bool {
        let mut settings = touch::gesture_settings(app);
        assert_eq!((settings.tap_seconds, settings.swipe_distance), (0.3, 50.0));
        settings.tap_seconds = 10.0; // However slow this machine is
        settings.swipe_seconds = 10.0;
        settings.long_press_seconds = 20.0;
        touch::set_gesture_settings(app, &settings);
        touch::set_mouse_touch(app, true); // Nothing happens without a window
        true
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        self.frame += 1;
        match self.frame {
            1 => {
                assert!(touch::touches(app).is_empty());
                app.bind_action("Jump", "Space").unwrap();
                app.bind_action_gamepad("Jump", 0, "South").unwrap();
                assert_eq!(app.action_label("Jump"), "Space");
                assert_eq!(app.action_label("Fly"), "Fly");
                touch::inject(app, 1, 500.0, 100.0, true);
                let finger = touch::touches(app)[0];
                assert_eq!((finger.id, finger.position), (1, (500.0, 100.0)));
                assert!(finger.began && !finger.ended);
                assert_eq!(app.last_input_device(), InputDevice::Touch);
                touch::inject(app, 1, 500.0, 100.0, false);
            }
            2 => {
                let taps = touch::gestures(app);
                assert_eq!(taps.len(), 1);
                assert_eq!((taps[0].gesture_type, taps[0].taps), (GestureType::Tap, 1));
                touch::inject(app, 2, 100.0, 300.0, true);
                touch::inject(app, 3, 740.0, 540.0, true);
            }
            3 => {
                assert!(self.jump.pressed && self.jump.down);
                touch::inject(app, 2, 300.0, 300.0, true);
                touch::inject(app, 4, 500.0, 100.0, true);
                let fingers = touch::touches(app);
                assert!(touch::wanted_by_ui(app, &fingers[0]));
                assert!(!touch::wanted_by_ui(app, &fingers[2]));
            }
            4 => {
                assert!(self.stick.0 > 0.99 && self.jump.down && !self.jump.pressed);
                let transform = touch::transform(app);
                assert_eq!((transform.fingers, transform.scale), (1, 1.0));
                touch::inject(app, 4, 500.0, 300.0, true);
                touch::inject(app, 4, 500.0, 300.0, false);
            }
            _ => {
                let swipe = touch::gestures(app)[0];
                assert_eq!(swipe.gesture_type, GestureType::Swipe);
                assert_eq!(swipe.direction, (0.0, 1.0));
                assert!(swipe.velocity.1 > 0.0);
                self.done.set(true);
                app.request_stop();
            }
        }
    }

    fn render(&mut self, app: &mut App) {
        app.ui_begin(800.0, 600.0);
        self.stick = touch::stick(app, "move", [0.0, 100.0, 400.0, 500.0], 0.0);
        self.jump = touch::button(app, "A", [700.0, 500.0, 80.0, 80.0]);
        app.ui_begin_panel("help", 600.0, 0.0, 100.0, 40.0);
        app.ui_action_glyph("Jump", 0.0);
        app.ui_end_panel();
        app.ui_draw_action_glyph("Jump", (400.0, 300.0), 64.0, 0.5);
        app.ui_end();
    }
}

#[test]
fn fingers_gestures_and_controls() {
    let game = Fingers::default();
    let done = game.done.clone();
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert!(done.get());
}
