//! Fingers on the screen, gestures and controls for the thumbs (#536). Pixels of the window, y pointing down, like the
//! mouse. The first finger moves the mouse, too, so a UI made for the mouse works.

use crate::{cstring, sys, App};

/// A finger on the screen.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Touch {
    /// The same until it is lifted
    pub id: u64,
    pub position: (f32, f32),
    pub start: (f32, f32),
    /// This frame
    pub delta: (f32, f32),
    pub pressure: f32,
    /// This frame. A quick tap begins and ends in the same one.
    pub began: bool,
    /// This frame; it isn't there in the next one
    pub ended: bool,
    /// Ended because the system took it: not a tap
    pub cancelled: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum GestureType {
    Tap,
    /// Told once, while the finger is down
    LongPress,
    /// A quick movement, told when the finger is lifted
    Swipe,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Gesture {
    pub gesture_type: GestureType,
    /// 1, 2 for a double tap... The first one was told as a tap, too
    pub taps: i32,
    /// The id of the finger
    pub touch: u64,
    /// Where it ended
    pub position: (f32, f32),
    pub start: (f32, f32),
    pub seconds: f32,
    /// Of a swipe: (1, 0) right, (-1, 0) left, (0, 1) down, (0, -1) up
    pub direction: (f32, f32),
    /// Pixels per second
    pub velocity: (f32, f32),
}

/// What the fingers did this frame, to move, zoom and turn something with them.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct TouchTransform {
    pub fingers: i32,
    pub center: (f32, f32),
    pub pan: (f32, f32),
    /// Pinch: multiply the zoom by it
    pub scale: f32,
    /// Radians, clockwise
    pub rotation: f32,
}

/// Pixels: on a phone, a finger covers about 40.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct GestureSettings {
    /// A finger that moved less than this is still
    pub slop: f32,
    /// Radians, before two fingers turn
    pub rotation_slop: f32,
    pub tap_seconds: f32,
    pub double_tap_seconds: f32,
    pub double_tap_distance: f32,
    pub long_press_seconds: f32,
    pub swipe_distance: f32,
    pub swipe_seconds: f32,
}

/// What [`button`] returns.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct TouchButton {
    pub down: bool,
    /// This frame
    pub pressed: bool,
    pub released: bool,
}

/// In the order in which they began.
pub fn touches(app: &App) -> Vec<Touch> {
    (0..unsafe { sys::mge_input_touch_count(app.raw) })
        .map(|i| {
            let mut t = unsafe { std::mem::zeroed::<sys::mge_touch>() };
            unsafe { sys::mge_input_touch_get(app.raw, i, &mut t) };
            Touch {
                id: t.id,
                position: (t.x, t.y),
                start: (t.start_x, t.start_y),
                delta: (t.delta_x, t.delta_y),
                pressure: t.pressure,
                began: t.began,
                ended: t.ended,
                cancelled: t.cancelled,
            }
        })
        .collect()
}

/// To try a game for phones with the mouse: the left button is a finger and, with Ctrl held, there is a second one on
/// the other side of the middle of the window. `MGE_MOUSE_TOUCH=1` does the same.
pub fn set_mouse_touch(app: &mut App, on: bool) {
    unsafe { sys::mge_input_set_mouse_touch(app.raw, on) }
}

/// Test helper: a finger that is there from now on or that moved, or (`down` = false) that is lifted.
pub fn inject(app: &mut App, id: u64, x: f32, y: f32, down: bool) {
    unsafe { sys::mge_test_inject_touch(app.raw, id, x, y, down) }
}

/// Of this frame. Fingers on the controls and panels of the UI don't count.
pub fn gestures(app: &App) -> Vec<Gesture> {
    (0..unsafe { sys::mge_gesture_count(app.raw) })
        .map(|i| {
            let mut g = unsafe { std::mem::zeroed::<sys::mge_gesture>() };
            unsafe { sys::mge_gesture_get(app.raw, i, &mut g) };
            Gesture {
                gesture_type: match g.type_ {
                    sys::MGE_GESTURE_LONG_PRESS => GestureType::LongPress,
                    sys::MGE_GESTURE_SWIPE => GestureType::Swipe,
                    _ => GestureType::Tap,
                },
                taps: g.taps,
                touch: g.touch,
                position: (g.x, g.y),
                start: (g.start_x, g.start_y),
                seconds: g.seconds,
                direction: (g.direction_x, g.direction_y),
                velocity: (g.velocity_x, g.velocity_y),
            }
        })
        .collect()
}

/// Of this frame, like [`gestures`].
pub fn transform(app: &App) -> TouchTransform {
    let mut t = unsafe { std::mem::zeroed::<sys::mge_touch_transform>() };
    unsafe { sys::mge_gesture_get_transform(app.raw, &mut t) };
    TouchTransform {
        fingers: t.fingers,
        center: (t.center_x, t.center_y),
        pan: (t.pan_x, t.pan_y),
        scale: t.scale,
        rotation: t.rotation,
    }
}

pub fn gesture_settings(app: &App) -> GestureSettings {
    let mut s = unsafe { std::mem::zeroed::<sys::mge_gesture_settings>() };
    unsafe { sys::mge_gesture_get_settings(app.raw, &mut s) };
    GestureSettings {
        slop: s.slop,
        rotation_slop: s.rotation_slop,
        tap_seconds: s.tap_seconds,
        double_tap_seconds: s.double_tap_seconds,
        double_tap_distance: s.double_tap_distance,
        long_press_seconds: s.long_press_seconds,
        swipe_distance: s.swipe_distance,
        swipe_seconds: s.swipe_seconds,
    }
}

pub fn set_gesture_settings(app: &mut App, settings: &GestureSettings) {
    let s = sys::mge_gesture_settings {
        slop: settings.slop,
        rotation_slop: settings.rotation_slop,
        tap_seconds: settings.tap_seconds,
        double_tap_seconds: settings.double_tap_seconds,
        double_tap_distance: settings.double_tap_distance,
        long_press_seconds: settings.long_press_seconds,
        swipe_distance: settings.swipe_distance,
        swipe_seconds: settings.swipe_seconds,
    };
    unsafe { sys::mge_gesture_set_settings(app.raw, &s) }
}

/// Between `ui_begin` and `ui_end`: a stick for the thumb that lands in `area` (x, y, width, height), without layout.
/// -1 to 1 like that of a gamepad, y pointing down. `radius`: in pixels x the scale of the UI, 0 = 60.
pub fn stick(app: &mut App, id: &str, area: [f32; 4], radius: f32) -> (f32, f32) {
    let id = cstring(id);
    let (mut x, mut y) = (0.0, 0.0);
    let [left, top, width, height] = area;
    unsafe {
        sys::mge_ui_touch_stick(
            app.raw,
            id.as_ptr(),
            left,
            top,
            width,
            height,
            radius,
            &mut x,
            &mut y,
        )
    };
    (x, y)
}

/// Between `ui_begin` and `ui_end`: a round button in `rect` (x, y, width, height), without layout. Several can be held
/// at once, with a stick.
pub fn button(app: &mut App, label: &str, rect: [f32; 4]) -> TouchButton {
    let label = cstring(label);
    let [x, y, width, height] = rect;
    let b = unsafe { sys::mge_ui_touch_button(app.raw, label.as_ptr(), x, y, width, height) };
    TouchButton {
        down: b.down,
        pressed: b.pressed,
        released: b.released,
    }
}

/// This finger landed on a control or a panel: the game should ignore it.
pub fn wanted_by_ui(app: &App, touch: &Touch) -> bool {
    let mut t = unsafe { std::mem::zeroed::<sys::mge_touch>() };
    t.id = touch.id;
    (t.x, t.y) = touch.position;
    (t.start_x, t.start_y) = touch.start;
    unsafe { sys::mge_ui_wants_touch(app.raw, &t) }
}
