//! Safe Rust API for miniGameEngine, on top of the stable C API (`mge-sys`, ADR 0006).
//!
//! ```no_run
//! struct Hello;
//! impl mge::Game for Hello {
//!     fn update(&mut self, app: &mut mge::App, _dt: f32) {
//!         if app.action_pressed("Quit") {
//!             app.request_stop();
//!         }
//!     }
//! }
//! mge::run(&mge::Config::new("Hello"), Hello);
//! ```
//!
//! Rules carried over from the C API: everything runs on the main thread (no handle is `Send`); resources
//! (meshes, sounds) are released when dropped – drop them in [`Game::shutdown`] (after the app ended they are
//! inert and dropping them is still safe, but the engine warns); component memory is plain data (`Copy` types,
//! `#[repr(C)]`).
#![deny(unsafe_op_in_unsafe_fn)]
// C enum types differ between platforms (i32 / u32): keep the casts portable
#![allow(clippy::unnecessary_cast)]

use std::ffi::{CStr, CString};
use std::fmt;
use std::marker::PhantomData;
use std::panic::{catch_unwind, AssertUnwindSafe};

pub use mge_sys as sys;

pub mod abilities;
pub mod accessibility;
pub mod acting;
pub mod attributes;
pub mod camera_motion;
pub mod crash;
pub mod fog;
pub mod fonts;
pub mod items;
pub mod jolt;
pub mod lighting2d;
pub mod math;
pub mod navigation;
pub mod net;
pub mod physics;
pub mod physics2d;
pub mod quests;
pub mod replay;
pub mod rigs;
pub mod services;
pub mod soft_body;
pub mod staging;
pub mod strategy;
pub mod terrain;
pub mod touch;
pub mod vehicle;
pub mod video;
pub mod views;
pub mod water;
pub mod worlds;

/// An error reported by the C API: its result code and `mge_last_error()` text.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Error {
    pub code: i32,
    pub message: String,
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "mge error {}: {}", self.code, self.message)
    }
}

impl std::error::Error for Error {}

pub type Result<T> = std::result::Result<T, Error>;

fn last_error(code: i32) -> Error {
    // SAFETY: mge_last_error returns a valid NUL-terminated thread-local string (never null)
    let message = unsafe { CStr::from_ptr(sys::mge_last_error()) }
        .to_string_lossy()
        .into_owned();
    Error { code, message }
}

fn check(result: sys::mge_result) -> Result<()> {
    if result == sys::MGE_OK {
        Ok(())
    } else {
        Err(last_error(result as i32))
    }
}

/// Copies a C string owned by the engine (`None` for NULL).
fn opt_string(ptr: *const std::os::raw::c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    // SAFETY: a NUL-terminated string the C API keeps alive until the next call
    Some(
        unsafe { CStr::from_ptr(ptr) }
            .to_string_lossy()
            .into_owned(),
    )
}

fn cstring(text: &str) -> CString {
    CString::new(text.replace('\0', "")).expect("no interior NUL")
}

/// Window and loop settings.
#[derive(Debug, Clone)]
pub struct Config {
    pub title: String,
    pub width: i32,
    pub height: i32,
    /// No window, GPU or audio: simulation only (tests, servers)
    pub headless: bool,
    pub vsync: bool,
    /// Fixed steps per second
    pub tick_rate: i32,
    /// Stop after this many frames (0 = run until `request_stop`)
    pub max_frames: i32,
}

impl Config {
    pub fn new(title: &str) -> Self {
        Self {
            title: title.to_owned(),
            width: 1280,
            height: 720,
            headless: false,
            vsync: true,
            tick_rate: 60,
            max_frames: 0,
        }
    }

    /// A headless configuration that stops after `frames` frames (tests).
    pub fn headless(frames: i32) -> Self {
        Self {
            headless: true,
            max_frames: frames,
            ..Self::new("headless")
        }
    }
}

/// The game: every callback receives the running [`App`]. All methods have empty defaults.
pub trait Game {
    /// Return false to abort start-up.
    fn init(&mut self, _app: &mut App) -> bool {
        true
    }
    fn fixed_update(&mut self, _app: &mut App, _dt: f32) {}
    fn update(&mut self, _app: &mut App, _dt: f32) {}
    fn render(&mut self, _app: &mut App) {}
    fn shutdown(&mut self, _app: &mut App) {}
}

struct Runner<G: Game> {
    game: G,
    panicked: bool,
}

/// Runs a callback, turning a panic into a stop request (a panic must not unwind into C).
fn guarded<G: Game>(
    raw: *mut sys::mge_app,
    user: *mut std::ffi::c_void,
    f: impl FnOnce(&mut G, &mut App),
) -> bool {
    // SAFETY: user_data is the Runner we passed to mge_app_run; callbacks run on the calling thread while it lives
    let runner = unsafe { &mut *(user as *mut Runner<G>) };
    if runner.panicked {
        return false;
    }
    let mut app = App {
        raw,
        _main_thread: PhantomData,
    };
    let result = catch_unwind(AssertUnwindSafe(|| f(&mut runner.game, &mut app)));
    if result.is_err() {
        runner.panicked = true;
        // SAFETY: raw is the live app of this callback
        unsafe { sys::mge_app_request_stop(raw) };
        return false;
    }
    true
}

unsafe extern "C" fn on_init<G: Game>(raw: *mut sys::mge_app, user: *mut std::ffi::c_void) -> bool {
    let mut ok = false;
    let survived = guarded::<G>(raw, user, |game, app| ok = game.init(app));
    survived && ok
}
unsafe extern "C" fn on_fixed_update<G: Game>(
    raw: *mut sys::mge_app,
    dt: f32,
    user: *mut std::ffi::c_void,
) {
    guarded::<G>(raw, user, |game, app| game.fixed_update(app, dt));
}
unsafe extern "C" fn on_update<G: Game>(
    raw: *mut sys::mge_app,
    dt: f32,
    user: *mut std::ffi::c_void,
) {
    guarded::<G>(raw, user, |game, app| game.update(app, dt));
}
unsafe extern "C" fn on_render<G: Game>(raw: *mut sys::mge_app, user: *mut std::ffi::c_void) {
    guarded::<G>(raw, user, |game, app| game.render(app));
}
unsafe extern "C" fn on_shutdown<G: Game>(raw: *mut sys::mge_app, user: *mut std::ffi::c_void) {
    guarded::<G>(raw, user, |game, app| game.shutdown(app));
}

/// Runs the game until it stops; returns the C API's exit code (0 = normal). A panic inside a callback stops
/// the app and is resumed here, after the engine shut down cleanly.
pub fn run<G: Game>(config: &Config, game: G) -> i32 {
    let title = cstring(&config.title);
    let raw_config = sys::mge_app_config {
        struct_size: std::mem::size_of::<sys::mge_app_config>(),
        title: title.as_ptr(),
        width: config.width,
        height: config.height,
        headless: config.headless,
        vsync: config.vsync,
        tick_rate: config.tick_rate,
        max_frames: config.max_frames,
        modules: if config.headless {
            sys::MGE_MODULE_NONE
        } else {
            sys::MGE_MODULE_DEFAULT
        } as u32,
    };
    let mut runner = Box::new(Runner {
        game,
        panicked: false,
    });
    let callbacks = sys::mge_app_callbacks {
        struct_size: std::mem::size_of::<sys::mge_app_callbacks>(),
        on_init: Some(on_init::<G>),
        on_fixed_update: Some(on_fixed_update::<G>),
        on_update: Some(on_update::<G>),
        on_render: Some(on_render::<G>),
        on_shutdown: Some(on_shutdown::<G>),
        user_data: (&mut *runner) as *mut Runner<G> as *mut std::ffi::c_void,
    };
    // SAFETY: config and callbacks outlive the call; the runner is boxed and outlives it too
    let code = unsafe { sys::mge_app_run(&raw_config, &callbacks) };
    // Tween and event closures die with the app
    let callback_panicked = callbacks::reset();
    if runner.panicked || callback_panicked {
        panic!("a game callback panicked (the app was stopped)");
    }
    code
}

/// An entity handle.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Entity(pub u64);

impl Entity {
    pub const NULL: Entity = Entity(sys::MGE_NULL_ENTITY as u64);
}

/// Built-in Transform component.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Transform {
    pub position: [f32; 3],
    /// Quaternion x, y, z, w
    pub rotation: [f32; 4],
    pub scale: [f32; 3],
}

impl Default for Transform {
    fn default() -> Self {
        Self {
            position: [0.0; 3],
            rotation: [0.0, 0.0, 0.0, 1.0],
            scale: [1.0; 3],
        }
    }
}

/// A runtime component type registered with [`App::register_component`].
pub struct ComponentId<T> {
    id: sys::mge_component_id,
    _type: PhantomData<T>,
}

impl<T> fmt::Debug for ComponentId<T> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "ComponentId({})", self.id)
    }
}

impl<T> Clone for ComponentId<T> {
    fn clone(&self) -> Self {
        *self
    }
}
impl<T> Copy for ComponentId<T> {}

/// Sound effect presets (sfxr-style).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SfxPreset {
    Jump,
    Coin,
    Hurt,
    Explosion,
    PowerUp,
    Click,
}

/// Which device had the last real input (for button prompts).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InputDevice {
    KeyboardMouse,
    Gamepad,
    /// Show the controls on the screen
    Touch,
}

/// Sun, hemisphere ambient and fog for the mesh renderer (`mge_lighting`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Lighting {
    /// Direction the sunlight travels (normalized by the engine)
    pub sun_direction: [f32; 3],
    pub sun_color: [f32; 3],
    pub sun_intensity: f32,
    pub sky_ambient: [f32; 3],
    pub ground_ambient: [f32; 3],
    pub fog_color: [f32; 3],
    /// 0 = no fog
    pub fog_density: f32,
}

impl Default for Lighting {
    fn default() -> Self {
        Self {
            sun_direction: [-0.4, -1.0, -0.3],
            sun_color: [1.0, 0.95, 0.85],
            sun_intensity: 1.0,
            sky_ambient: [0.35, 0.4, 0.5],
            ground_ambient: [0.2, 0.18, 0.15],
            fog_color: [0.6, 0.7, 0.8],
            fog_density: 0.0,
        }
    }
}

/// The running application, handed to every [`Game`] callback. Not `Send`: main thread only.
pub struct App {
    raw: *mut sys::mge_app,
    _main_thread: PhantomData<*mut ()>,
}

impl App {
    pub fn raw(&self) -> *mut sys::mge_app {
        self.raw
    }

    pub fn request_stop(&mut self) {
        // SAFETY: raw is the live app for the duration of the callback (same below)
        unsafe { sys::mge_app_request_stop(self.raw) }
    }
    pub fn delta(&self) -> f32 {
        unsafe { sys::mge_time_delta(self.raw) }
    }
    /// The fixed step (1 / tick rate).
    pub fn fixed_delta(&self) -> f32 {
        unsafe { sys::mge_time_fixed_delta(self.raw) }
    }
    /// Interpolation factor between the last two fixed steps (for rendering).
    pub fn alpha(&self) -> f32 {
        unsafe { sys::mge_time_alpha(self.raw) }
    }
    /// Scaled seconds since the start.
    pub fn elapsed(&self) -> f64 {
        unsafe { sys::mge_time_elapsed(self.raw) }
    }
    pub fn frame_count(&self) -> u64 {
        unsafe { sys::mge_time_frame_count(self.raw) }
    }
    /// 0 pauses, 1 = normal speed.
    pub fn set_time_scale(&mut self, scale: f32) {
        unsafe { sys::mge_time_set_scale(self.raw, scale) }
    }

    // --- Input ---
    pub fn bind_action(&mut self, action: &str, key: &str) -> Result<()> {
        let (a, k) = (cstring(action), cstring(key));
        check(unsafe { sys::mge_input_bind_action(self.raw, a.as_ptr(), k.as_ptr()) })
    }
    pub fn bind_axis(&mut self, axis: &str, negative_key: &str, positive_key: &str) -> Result<()> {
        let (a, n, p) = (cstring(axis), cstring(negative_key), cstring(positive_key));
        check(unsafe { sys::mge_input_bind_axis(self.raw, a.as_ptr(), n.as_ptr(), p.as_ptr()) })
    }
    pub fn action_pressed(&self, action: &str) -> bool {
        let a = cstring(action);
        unsafe { sys::mge_input_is_action_pressed(self.raw, a.as_ptr()) }
    }
    pub fn action_down(&self, action: &str) -> bool {
        let a = cstring(action);
        unsafe { sys::mge_input_is_action_down(self.raw, a.as_ptr()) }
    }
    pub fn action_released(&self, action: &str) -> bool {
        let a = cstring(action);
        unsafe { sys::mge_input_is_action_released(self.raw, a.as_ptr()) }
    }
    /// Test helper: presses or releases a key by name (headless tests, replays).
    pub fn inject_key(&mut self, key: &str, down: bool) {
        let k = cstring(key);
        unsafe { sys::mge_test_inject_key(self.raw, k.as_ptr(), down) }
    }
    pub fn axis(&self, axis: &str) -> f32 {
        let a = cstring(axis);
        unsafe { sys::mge_input_get_axis(self.raw, a.as_ptr()) }
    }
    /// Mouse movement since the last frame, in pixels (x right, y down).
    pub fn mouse_delta(&self) -> (f32, f32) {
        let (mut dx, mut dy) = (0.0f32, 0.0f32);
        unsafe { sys::mge_input_mouse_delta(self.raw, &mut dx, &mut dy) };
        (dx, dy)
    }
    pub fn set_cursor_locked(&mut self, locked: bool) {
        unsafe { sys::mge_input_set_cursor_lock(self.raw, locked) }
    }

    // --- Gamepads (slots 0..3; names as in mge_c.h: "South", "DpadUp", "LeftX", "LeftTrigger"…) ---
    pub fn gamepad_count(&self) -> i32 {
        unsafe { sys::mge_input_gamepad_count(self.raw) }
    }
    pub fn gamepad_connected(&self, gamepad: i32) -> bool {
        unsafe { sys::mge_input_gamepad_connected(self.raw, gamepad) }
    }
    /// Device name ("" when the slot is empty).
    pub fn gamepad_name(&self, gamepad: i32) -> String {
        // SAFETY: a valid NUL-terminated string until the next frame; copied out at once
        unsafe { CStr::from_ptr(sys::mge_input_gamepad_name(self.raw, gamepad)) }
            .to_string_lossy()
            .into_owned()
    }
    /// The control of an action to put in a sentence, on the device that was used last: "E", "Space", "A", or "Cross"
    /// with a gamepad of PlayStation. [`App::ui_action_glyph`] is the picture of it.
    pub fn action_label(&self, action: &str) -> String {
        let action = cstring(action);
        // SAFETY: a valid NUL-terminated string until the next call; copied out at once
        unsafe { CStr::from_ptr(sys::mge_input_action_label(self.raw, action.as_ptr())) }
            .to_string_lossy()
            .into_owned()
    }
    /// Between `ui_begin` and `ui_end`: a picture of the control of an action, a key or a button as it is on the
    /// gamepad in use. `height`: 0 = that of the text around it.
    pub fn ui_action_glyph(&mut self, action: &str, height: f32) {
        let action = cstring(action);
        unsafe { sys::mge_ui_action_glyph(self.raw, action.as_ptr(), height) }
    }
    /// The same around a point, without layout.
    pub fn ui_draw_action_glyph(
        &mut self,
        action: &str,
        center: (f32, f32),
        height: f32,
        alpha: f32,
    ) {
        let action = cstring(action);
        unsafe {
            sys::mge_ui_draw_action_glyph(
                self.raw,
                action.as_ptr(),
                center.0,
                center.1,
                height,
                alpha,
            )
        }
    }
    pub fn gamepad_button_down(&self, gamepad: i32, button: &str) -> bool {
        let b = cstring(button);
        unsafe { sys::mge_input_gamepad_button_down(self.raw, gamepad, b.as_ptr()) }
    }
    pub fn gamepad_button_pressed(&self, gamepad: i32, button: &str) -> bool {
        let b = cstring(button);
        unsafe { sys::mge_input_gamepad_button_pressed(self.raw, gamepad, b.as_ptr()) }
    }
    pub fn gamepad_button_released(&self, gamepad: i32, button: &str) -> bool {
        let b = cstring(button);
        unsafe { sys::mge_input_gamepad_button_released(self.raw, gamepad, b.as_ptr()) }
    }
    /// Axis value with deadzone: sticks -1..1 (y down), triggers 0..1.
    pub fn gamepad_axis(&self, gamepad: i32, axis: &str) -> f32 {
        let a = cstring(axis);
        unsafe { sys::mge_input_gamepad_axis(self.raw, gamepad, a.as_ptr()) }
    }
    /// Left or right stick with a radial deadzone.
    pub fn gamepad_stick(&self, gamepad: i32, left: bool) -> (f32, f32) {
        let (mut x, mut y) = (0.0f32, 0.0f32);
        unsafe { sys::mge_input_gamepad_stick(self.raw, gamepad, left, &mut x, &mut y) };
        (x, y)
    }
    /// Rumble with intensities in [0, 1]; false without a platform or when the slot is empty.
    pub fn gamepad_rumble(&mut self, gamepad: i32, low: f32, high: f32, duration_ms: u32) -> bool {
        unsafe { sys::mge_input_gamepad_rumble(self.raw, gamepad, low, high, duration_ms) }
    }
    pub fn last_input_device(&self) -> InputDevice {
        match unsafe { sys::mge_input_last_device(self.raw) } {
            sys::MGE_INPUT_DEVICE_GAMEPAD => InputDevice::Gamepad,
            sys::MGE_INPUT_DEVICE_TOUCH => InputDevice::Touch,
            _ => InputDevice::KeyboardMouse,
        }
    }
    /// Slot of the gamepad with the last input.
    pub fn last_gamepad(&self) -> i32 {
        unsafe { sys::mge_input_last_gamepad(self.raw) }
    }
    /// Adds a gamepad button to an action (alongside its key).
    pub fn bind_action_gamepad(&mut self, action: &str, gamepad: i32, button: &str) -> Result<()> {
        let (a, b) = (cstring(action), cstring(button));
        check(unsafe {
            sys::mge_input_bind_action_gamepad(self.raw, a.as_ptr(), gamepad, b.as_ptr())
        })
    }
    /// Adds a gamepad axis (× scale) to an axis binding.
    pub fn bind_axis_gamepad(
        &mut self,
        axis: &str,
        gamepad: i32,
        gamepad_axis: &str,
        scale: f32,
    ) -> Result<()> {
        let (a, g) = (cstring(axis), cstring(gamepad_axis));
        check(unsafe {
            sys::mge_input_bind_axis_gamepad(self.raw, a.as_ptr(), gamepad, g.as_ptr(), scale)
        })
    }
    /// Test helper: plugs or unplugs a virtual gamepad (headless tests, replays).
    pub fn inject_gamepad(&mut self, gamepad: i32, connected: bool, name: &str) {
        let n = cstring(name);
        unsafe { sys::mge_test_inject_gamepad(self.raw, gamepad, connected, n.as_ptr()) }
    }
    /// Test helper: sets a virtual gamepad button.
    pub fn inject_gamepad_button(&mut self, gamepad: i32, button: &str, down: bool) {
        let b = cstring(button);
        unsafe { sys::mge_test_inject_gamepad_button(self.raw, gamepad, b.as_ptr(), down) }
    }
    /// Test helper: sets a virtual gamepad axis (raw value, before the deadzone).
    pub fn inject_gamepad_axis(&mut self, gamepad: i32, axis: &str, value: f32) {
        let a = cstring(axis);
        unsafe { sys::mge_test_inject_gamepad_axis(self.raw, gamepad, a.as_ptr(), value) }
    }

    // --- Entities and components ---
    pub fn create_entity(&mut self) -> Entity {
        Entity(unsafe { sys::mge_entity_create(self.raw) })
    }
    pub fn destroy_entity(&mut self, entity: Entity) {
        unsafe { sys::mge_entity_destroy(self.raw, entity.0) }
    }
    pub fn is_valid(&self, entity: Entity) -> bool {
        unsafe { sys::mge_entity_is_valid(self.raw, entity.0) }
    }
    pub fn set_transform(&mut self, entity: Entity, t: &Transform) -> Result<()> {
        let raw = sys::mge_transform {
            position: t.position,
            rotation: t.rotation,
            scale: t.scale,
        };
        check(unsafe { sys::mge_transform_set(self.raw, entity.0, &raw) })
    }
    pub fn transform(&self, entity: Entity) -> Option<Transform> {
        let mut raw = sys::mge_transform::default();
        let ok = unsafe { sys::mge_transform_get(self.raw, entity.0, &mut raw) } == sys::MGE_OK;
        ok.then_some(Transform {
            position: raw.position,
            rotation: raw.rotation,
            scale: raw.scale,
        })
    }

    /// Registers a plain-data component type (`#[repr(C)]` recommended). Registering the same name with the
    /// same layout again returns the same id.
    pub fn register_component<T: Copy + 'static>(&mut self, name: &str) -> Result<ComponentId<T>> {
        let n = cstring(name);
        let id = unsafe {
            sys::mge_component_register(
                self.raw,
                n.as_ptr(),
                std::mem::size_of::<T>(),
                std::mem::align_of::<T>(),
            )
        };
        if id == sys::MGE_INVALID_COMPONENT_ID {
            return Err(last_error(-1));
        }
        Ok(ComponentId {
            id,
            _type: PhantomData,
        })
    }
    /// Adds (or overwrites) the component with `value`.
    pub fn add_component<T: Copy + 'static>(
        &mut self,
        entity: Entity,
        id: ComponentId<T>,
        value: T,
    ) -> Result<()> {
        let ptr = unsafe { sys::mge_component_add(self.raw, entity.0, id.id) } as *mut T;
        if ptr.is_null() {
            return Err(last_error(-1));
        }
        // SAFETY: the pool allocated size_of::<T>() bytes with T's alignment for this id
        unsafe { ptr.write(value) };
        Ok(())
    }
    /// A copy of the component, if the entity has it.
    pub fn component<T: Copy + 'static>(&self, entity: Entity, id: ComponentId<T>) -> Option<T> {
        let ptr = unsafe { sys::mge_component_get(self.raw, entity.0, id.id) } as *const T;
        // SAFETY: as above; the value is copied out before any other engine call can move it
        (!ptr.is_null()).then(|| unsafe { ptr.read() })
    }
    /// Updates the component in place with `f` (no-op if missing).
    pub fn update_component<T: Copy + 'static>(
        &mut self,
        entity: Entity,
        id: ComponentId<T>,
        f: impl FnOnce(&mut T),
    ) -> bool {
        let ptr = unsafe { sys::mge_component_get(self.raw, entity.0, id.id) } as *mut T;
        if ptr.is_null() {
            return false;
        }
        // SAFETY: valid and exclusively borrowed for the duration of `f` (f cannot reach the app)
        f(unsafe { &mut *ptr });
        true
    }
    pub fn has_component<T>(&self, entity: Entity, id: ComponentId<T>) -> bool {
        unsafe { sys::mge_component_has(self.raw, entity.0, id.id) }
    }
    pub fn remove_component<T>(&mut self, entity: Entity, id: ComponentId<T>) {
        unsafe { sys::mge_component_remove(self.raw, entity.0, id.id) }
    }

    /// Calls `f` for every entity with the component (entities added meanwhile are not visited).
    pub fn each<T: Copy + 'static>(
        &mut self,
        id: ComponentId<T>,
        mut f: impl FnMut(Entity, &mut T),
    ) {
        let mut visit = |entity: Entity, components: *mut *mut std::ffi::c_void| {
            // SAFETY: the C API passes one valid pointer per requested id, exclusively for this call
            f(entity, unsafe { &mut *(*components as *mut T) })
        };
        self.each_raw(&[id.id], &mut visit);
    }
    /// Calls `f` for every entity with both components. Panics if both ids are the same.
    pub fn each2<A: Copy + 'static, B: Copy + 'static>(
        &mut self,
        a: ComponentId<A>,
        b: ComponentId<B>,
        mut f: impl FnMut(Entity, &mut A, &mut B),
    ) {
        assert_ne!(a.id, b.id, "each2 needs two different components");
        let mut visit = |entity: Entity, components: *mut *mut std::ffi::c_void| {
            // SAFETY: two valid pointers to different pools, exclusively for this call
            unsafe {
                f(
                    entity,
                    &mut *(*components as *mut A),
                    &mut *(*components.add(1) as *mut B),
                )
            }
        };
        self.each_raw(&[a.id, b.id], &mut visit);
    }
    /// Keeps the entities with both components together in memory, for a faster [`App::each2`] over them (in either
    /// order). Call it once, at the start. A component can be in one group only.
    pub fn group2<A: Copy + 'static, B: Copy + 'static>(
        &mut self,
        a: ComponentId<A>,
        b: ComponentId<B>,
    ) -> Result<()> {
        let ids = [a.id, b.id];
        check(unsafe { sys::mge_component_group(self.raw, ids.as_ptr(), ids.len()) })
    }
    fn each_raw(
        &mut self,
        ids: &[sys::mge_component_id],
        visit: &mut dyn FnMut(Entity, *mut *mut std::ffi::c_void),
    ) {
        type Visit<'a> = &'a mut dyn FnMut(Entity, *mut *mut std::ffi::c_void);
        unsafe extern "C" fn trampoline(
            entity: sys::mge_entity,
            components: *mut *mut std::ffi::c_void,
            user: *mut std::ffi::c_void,
        ) {
            // SAFETY: user is the &mut Visit on each_raw's stack, alive for the whole iteration
            let visit = unsafe { &mut *(user as *mut Visit) };
            // A panic must not unwind into C: stop visiting and re-raise after the iteration
            if catch_unwind(AssertUnwindSafe(|| visit(Entity(entity), components))).is_err() {
                callbacks::mark_panicked();
            }
        }
        let mut visit: Visit = visit;
        unsafe {
            sys::mge_component_each(
                self.raw,
                ids.as_ptr(),
                ids.len(),
                Some(trampoline),
                &mut visit as *mut Visit as *mut std::ffi::c_void,
            )
        }
    }
    /// Describes a field so scenes and saves include it, e.g.
    /// `app.add_component_field(health, "current", FieldType::F32, std::mem::offset_of!(Health, current))`.
    pub fn add_component_field<T>(
        &mut self,
        id: ComponentId<T>,
        name: &str,
        field: FieldType,
        offset: usize,
    ) -> Result<()> {
        let n = cstring(name);
        if unsafe { sys::mge_component_add_field(self.raw, id.id, n.as_ptr(), field as _, offset) }
        {
            Ok(())
        } else {
            Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT))
        }
    }
    /// Runs `system(app, dt)` in a phase every frame (Fixed: every fixed step) until the app ends.
    pub fn add_system(
        &mut self,
        phase: SystemPhase,
        name: &str,
        system: impl FnMut(&mut App, f32) + 'static,
    ) -> Result<()> {
        let key = callbacks::insert(callbacks::Callback::System(Box::new(system)));
        let n = cstring(name);
        let result = check(unsafe {
            sys::mge_system_add(
                self.raw,
                phase as _,
                n.as_ptr(),
                Some(callbacks::system),
                key as usize as *mut std::ffi::c_void,
            )
        });
        if result.is_err() {
            callbacks::remove(key);
        }
        result
    }

    // --- Scenes (#208) ---
    pub fn save_scene(&mut self, path: &str) -> Result<()> {
        let p = cstring(path);
        check(unsafe { sys::mge_scene_save(self.raw, p.as_ptr()) })
    }
    pub fn load_scene(&mut self, path: &str) -> Result<usize> {
        let p = cstring(path);
        let n = unsafe { sys::mge_scene_load(self.raw, p.as_ptr()) };
        if n < 0 {
            Err(last_error(-1))
        } else {
            Ok(n as usize)
        }
    }

    // --- Rendering (inside Game::render) ---
    pub fn set_camera(&mut self, view: &[f32; 16], proj: &[f32; 16]) {
        unsafe { sys::mge_renderer_set_camera(self.raw, view.as_ptr(), proj.as_ptr()) }
    }
    pub fn draw_mesh(&mut self, mesh: &Mesh, model: &[f32; 16], color: [f32; 4]) {
        unsafe { sys::mge_renderer_draw_mesh(self.raw, mesh.raw, model.as_ptr(), color.as_ptr()) }
    }
    pub fn advance_sky(&mut self, hours: f32) {
        unsafe { sys::mge_sky_advance_time(self.raw, hours) }
    }
    /// Sky time of day in hours (0..24).
    pub fn set_time_of_day(&mut self, hour: f32) {
        unsafe { sys::mge_sky_set_time_of_day(self.raw, hour) }
    }
    pub fn set_lighting(&mut self, lighting: &Lighting) {
        let raw = sys::mge_lighting {
            sun_dir: lighting.sun_direction,
            sun_color: lighting.sun_color,
            sun_intensity: lighting.sun_intensity,
            sky_ambient: lighting.sky_ambient,
            ground_ambient: lighting.ground_ambient,
            fog_color: lighting.fog_color,
            fog_density: lighting.fog_density,
        };
        unsafe { sys::mge_renderer_set_lighting(self.raw, &raw) }
    }
    pub fn text(&mut self, x: f32, y: f32, text: &str, scale: f32, color: [f32; 4]) {
        let t = cstring(text);
        unsafe { sys::mge_ui_text(self.raw, x, y, t.as_ptr(), scale, color.as_ptr()) }
    }
    pub fn rect(&mut self, x: f32, y: f32, w: f32, h: f32, color: [f32; 4]) {
        unsafe { sys::mge_ui_rect(self.raw, x, y, w, h, color.as_ptr()) }
    }
    pub fn rect_outline(
        &mut self,
        x: f32,
        y: f32,
        w: f32,
        h: f32,
        color: [f32; 4],
        thickness: f32,
    ) {
        unsafe { sys::mge_ui_rect_outline(self.raw, x, y, w, h, color.as_ptr(), thickness) }
    }
    pub fn line(&mut self, from: [f32; 2], to: [f32; 2], color: [f32; 4], thickness: f32) {
        unsafe {
            sys::mge_ui_line(
                self.raw,
                from[0],
                from[1],
                to[0],
                to[1],
                color.as_ptr(),
                thickness,
            )
        }
    }

    // --- Rendering setup (#381) ---
    /// Like [`App::draw_mesh`], sampling a texture (`None` = white) with the mesh's UVs.
    pub fn draw_textured(&mut self, mesh: &Mesh, model: &[f32; 16], texture: Option<&Texture>) {
        let t = texture.map_or(std::ptr::null_mut(), |t| t.raw);
        unsafe { sys::mge_renderer_draw_textured(self.raw, mesh.raw, model.as_ptr(), t) }
    }
    /// A textured 2D quad in the UI layer (logical pixels, y down).
    pub fn image(&mut self, texture: &Texture, x: f32, y: f32, w: f32, h: f32, color: [f32; 4]) {
        unsafe { sys::mge_ui_image(self.raw, texture.raw, x, y, w, h, color.as_ptr()) }
    }
    /// Turns post-processing on with these settings, or every effect off with `None`.
    pub fn set_post(&mut self, settings: Option<&PostSettings>) -> Result<()> {
        match settings {
            Some(s) => {
                let raw = s.to_raw();
                check(unsafe { sys::mge_renderer_set_post(self.raw, &raw) })
            }
            None => check(unsafe { sys::mge_renderer_set_post(self.raw, std::ptr::null()) }),
        }
    }
    /// For a cut to another camera or place, before the next frame is drawn: TAA forgets the frames before it and
    /// the jump isn't blurred as motion. A camera that turns more than 30 degrees at once does it by itself.
    pub fn reset_history(&mut self) -> Result<()> {
        check(unsafe { sys::mge_renderer_reset_history(self.raw) })
    }
    /// Adds a material for the [`Decal`] components that name it, or changes it. The textures are copied.
    pub fn set_decal_material(&mut self, name: &str, material: &DecalMaterial) -> Result<()> {
        let mut raw: sys::mge_decal_material = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_decal_material_default(&mut raw) };
        let texture = |t: Option<&Texture>| t.map_or(std::ptr::null(), |t| t.raw as *const _);
        raw.albedo = texture(material.albedo);
        raw.normal = texture(material.normal);
        raw.metallic_roughness = texture(material.metallic_roughness);
        raw.roughness = material.roughness;
        raw.metallic = material.metallic;
        raw.normal_scale = material.normal_scale;
        raw.albedo_strength = material.albedo_strength;
        raw.emissive = material.emissive;
        let name = cstring(name);
        check(unsafe { sys::mge_decal_material_set(self.raw, name.as_ptr(), &raw) })
    }
    pub fn set_decal(&mut self, entity: Entity, decal: &Decal) -> Result<()> {
        let material = cstring(&decal.material);
        let raw = decal.to_raw(&material);
        check(unsafe { sys::mge_decal_set(self.raw, entity.0, &raw) })
    }
    pub fn decal(&self, entity: Entity) -> Option<Decal> {
        let mut raw: sys::mge_decal = unsafe { std::mem::zeroed() };
        let r = unsafe { sys::mge_decal_get(self.raw, entity.0, &mut raw) };
        (r == sys::MGE_OK).then(|| Decal::from_raw(&raw))
    }
    pub fn has_decal(&self, entity: Entity) -> bool {
        unsafe { sys::mge_decal_has(self.raw, entity.0) }
    }
    pub fn remove_decal(&mut self, entity: Entity) {
        unsafe { sys::mge_decal_remove(self.raw, entity.0) }
    }
    /// A new entity with the decal on a surface, such as where a ray hit: upright on a wall, and turned
    /// counter-clockwise by `angle` degrees.
    pub fn place_decal(
        &mut self,
        decal: &Decal,
        point: [f32; 3],
        normal: [f32; 3],
        angle: f32,
    ) -> Entity {
        let material = cstring(&decal.material);
        let raw = decal.to_raw(&material);
        Entity(unsafe {
            sys::mge_decal_place(self.raw, &raw, point.as_ptr(), normal.as_ptr(), angle)
        })
    }
    /// Sun shadows for the recorded 3D draws.
    pub fn set_shadows(&mut self, settings: &ShadowSettings) -> Result<()> {
        let raw = settings.to_raw();
        check(unsafe { sys::mge_renderer_set_shadows(self.raw, &raw) })
    }
    /// Lets the GPU decide which meshes and models each camera sees, without those behind others, and draw them
    /// with few commands (off by default). Same image, for thousands of draws per frame, best with the same
    /// draws in the same order each frame.
    pub fn set_gpu_driven(&mut self, enabled: bool) -> Result<()> {
        check(unsafe { sys::mge_renderer_set_gpu_driven(self.raw, enabled) })
    }
    /// The lighting used this frame (the set one, or the day/night one with auto lighting).
    pub fn lighting(&self) -> Lighting {
        let mut raw: sys::mge_lighting = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_renderer_get_lighting(self.raw, &mut raw) };
        Lighting {
            sun_direction: raw.sun_dir,
            sun_color: raw.sun_color,
            sun_intensity: raw.sun_intensity,
            sky_ambient: raw.sky_ambient,
            ground_ambient: raw.ground_ambient,
            fog_color: raw.fog_color,
            fog_density: raw.fog_density,
        }
    }
    pub fn set_sky_enabled(&mut self, enabled: bool) {
        unsafe { sys::mge_sky_set_enabled(self.raw, enabled) }
    }
    pub fn time_of_day(&self) -> f32 {
        unsafe { sys::mge_sky_get_time_of_day(self.raw) }
    }
    /// Seconds per 24 hours; > 0 advances the sky every frame.
    pub fn set_day_length(&mut self, seconds: f32) {
        unsafe { sys::mge_sky_set_day_length(self.raw, seconds) }
    }
    /// With auto lighting the sun, ambient and fog follow the time of day.
    pub fn set_sky_auto_lighting(&mut self, enabled: bool) {
        unsafe { sys::mge_sky_set_auto_lighting(self.raw, enabled) }
    }
    pub fn set_point_light(&mut self, entity: Entity, light: &PointLight) -> Result<()> {
        let raw = light.to_raw();
        check(unsafe { sys::mge_point_light_set(self.raw, entity.0, &raw) })
    }
    pub fn point_light(&self, entity: Entity) -> Option<PointLight> {
        let mut raw: sys::mge_point_light = unsafe { std::mem::zeroed() };
        let r = unsafe { sys::mge_point_light_get(self.raw, entity.0, &mut raw) };
        (r == sys::MGE_OK).then(|| PointLight::from_raw(&raw))
    }
    pub fn has_point_light(&self, entity: Entity) -> bool {
        unsafe { sys::mge_point_light_has(self.raw, entity.0) }
    }
    pub fn remove_point_light(&mut self, entity: Entity) {
        unsafe { sys::mge_point_light_remove(self.raw, entity.0) }
    }
    pub fn set_spot_light(&mut self, entity: Entity, light: &SpotLight) -> Result<()> {
        let raw = light.to_raw();
        check(unsafe { sys::mge_spot_light_set(self.raw, entity.0, &raw) })
    }
    pub fn spot_light(&self, entity: Entity) -> Option<SpotLight> {
        let mut raw: sys::mge_spot_light = unsafe { std::mem::zeroed() };
        let r = unsafe { sys::mge_spot_light_get(self.raw, entity.0, &mut raw) };
        (r == sys::MGE_OK).then(|| SpotLight::from_raw(&raw))
    }
    pub fn has_spot_light(&self, entity: Entity) -> bool {
        unsafe { sys::mge_spot_light_has(self.raw, entity.0) }
    }
    pub fn remove_spot_light(&mut self, entity: Entity) {
        unsafe { sys::mge_spot_light_remove(self.raw, entity.0) }
    }
    /// Asynchronous loads since the last [`App::reset_asset_progress`].
    pub fn asset_progress(&self) -> AssetProgress {
        let p = unsafe { sys::mge_assets_progress(self.raw) };
        AssetProgress {
            requested: p.requested,
            completed: p.completed,
            failed: p.failed,
            fraction: p.fraction,
        }
    }
    pub fn reset_asset_progress(&mut self) {
        unsafe { sys::mge_assets_reset_progress(self.raw) }
    }
    /// Blocks until every pending load is uploaded.
    pub fn finish_assets(&mut self) {
        unsafe { sys::mge_assets_finish_all(self.raw) }
    }

    // --- Immediate-mode UI toolkit (#378) ---
    /// Starts the UI for this frame (in `render`); sizes <= 0 use the window's logical size.
    pub fn ui_begin(&mut self, width: f32, height: f32) {
        unsafe { sys::mge_ui_begin(self.raw, width, height) }
    }
    /// Ends and draws the UI.
    pub fn ui_end(&mut self) {
        unsafe { sys::mge_ui_end(self.raw) }
    }
    pub fn ui_set_scale(&mut self, scale: f32) {
        unsafe { sys::mge_ui_set_scale(self.raw, scale) }
    }
    /// A panel with a background; children stack vertically. 0 width/height fits the content.
    pub fn ui_begin_panel(&mut self, id: &str, x: f32, y: f32, width: f32, height: f32) {
        let i = cstring(id);
        unsafe { sys::mge_ui_begin_panel(self.raw, i.as_ptr(), x, y, width, height) }
    }
    pub fn ui_begin_panel_anchored(&mut self, id: &str, anchor: UiAnchor, width: f32, height: f32) {
        let i = cstring(id);
        unsafe {
            sys::mge_ui_begin_panel_anchored(self.raw, i.as_ptr(), anchor as _, width, height)
        }
    }
    pub fn ui_end_panel(&mut self) {
        unsafe { sys::mge_ui_end_panel(self.raw) }
    }
    pub fn ui_begin_row(&mut self) {
        unsafe { sys::mge_ui_begin_row(self.raw) }
    }
    pub fn ui_begin_column(&mut self) {
        unsafe { sys::mge_ui_begin_column(self.raw) }
    }
    pub fn ui_end_layout(&mut self) {
        unsafe { sys::mge_ui_end_layout(self.raw) }
    }
    pub fn ui_spacer(&mut self, pixels: f32) {
        unsafe { sys::mge_ui_spacer(self.raw, pixels) }
    }
    pub fn ui_label(&mut self, text: &str) {
        let t = cstring(text);
        unsafe { sys::mge_ui_label(self.raw, t.as_ptr()) }
    }
    /// True on the frame it is clicked or confirmed. `"Play##menu"` shows "Play" with its own id.
    pub fn ui_button(&mut self, label: &str) -> bool {
        let l = cstring(label);
        unsafe { sys::mge_ui_button(self.raw, l.as_ptr()) }
    }
    /// True when it changed `value`.
    pub fn ui_toggle(&mut self, label: &str, value: &mut bool) -> bool {
        let l = cstring(label);
        unsafe { sys::mge_ui_toggle(self.raw, l.as_ptr(), value) }
    }
    /// True when it changed `value`.
    pub fn ui_slider(
        &mut self,
        label: &str,
        value: &mut f32,
        min: f32,
        max: f32,
        step: f32,
    ) -> bool {
        let l = cstring(label);
        unsafe { sys::mge_ui_slider(self.raw, l.as_ptr(), value, min, max, step) }
    }
    /// Single-line input of at most `max_bytes` UTF-8 bytes; true when it changed `text`.
    pub fn ui_text_field(&mut self, label: &str, text: &mut String, max_bytes: usize) -> bool {
        let l = cstring(label);
        let mut buffer = vec![0u8; max_bytes + 1];
        let mut n = text.len().min(max_bytes);
        while !text.is_char_boundary(n) {
            n -= 1;
        }
        buffer[..n].copy_from_slice(&text.as_bytes()[..n]);
        let changed = unsafe {
            sys::mge_ui_text_field(
                self.raw,
                l.as_ptr(),
                buffer.as_mut_ptr().cast(),
                buffer.len(),
            )
        };
        if changed {
            let end = buffer.iter().position(|&b| b == 0).unwrap_or(buffer.len());
            *text = String::from_utf8_lossy(&buffer[..end]).into_owned();
        }
        changed
    }
    pub fn ui_progress_bar(&mut self, fraction: f32, overlay: Option<&str>) {
        let o = overlay.map(cstring);
        let p = o.as_ref().map_or(std::ptr::null(), |c| c.as_ptr());
        unsafe { sys::mge_ui_progress_bar(self.raw, fraction, p) }
    }
    /// Escape / gamepad East this frame.
    pub fn ui_back_pressed(&mut self) -> bool {
        unsafe { sys::mge_ui_back_pressed(self.raw) }
    }
    /// The mouse is over a panel (ignore the click in the game).
    pub fn ui_wants_mouse(&mut self) -> bool {
        unsafe { sys::mge_ui_wants_mouse(self.raw) }
    }
    /// A text field has the focus.
    pub fn ui_wants_text_input(&mut self) -> bool {
        unsafe { sys::mge_ui_wants_text_input(self.raw) }
    }
    /// Draw commands of the last UI frame (for tests).
    pub fn ui_command_count(&mut self) -> usize {
        unsafe { sys::mge_ui_command_count(self.raw) }
    }

    // --- Camera component (#383) ---
    pub fn set_camera_component(&mut self, entity: Entity, camera: &Camera) -> Result<()> {
        let raw = sys::mge_camera {
            fov_y: camera.fov_y,
            near_plane: camera.near_plane,
            far_plane: camera.far_plane,
            is_orthographic: camera.orthographic,
            ortho_size: camera.ortho_size,
        };
        check(unsafe { sys::mge_camera_set(self.raw, entity.0, &raw) })
    }
    pub fn camera_component(&self, entity: Entity) -> Option<Camera> {
        let mut raw: sys::mge_camera = unsafe { std::mem::zeroed() };
        let r = unsafe { sys::mge_camera_get(self.raw, entity.0, &mut raw) };
        (r == sys::MGE_OK).then_some(Camera {
            fov_y: raw.fov_y,
            near_plane: raw.near_plane,
            far_plane: raw.far_plane,
            orthographic: raw.is_orthographic,
            ortho_size: raw.ortho_size,
        })
    }
    pub fn has_camera_component(&self, entity: Entity) -> bool {
        unsafe { sys::mge_camera_has(self.raw, entity.0) }
    }
    pub fn remove_camera_component(&mut self, entity: Entity) {
        unsafe { sys::mge_camera_remove(self.raw, entity.0) }
    }

    // --- More components (#383) ---
    pub fn has_transform(&self, entity: Entity) -> bool {
        unsafe { sys::mge_transform_has(self.raw, entity.0) }
    }
    pub fn remove_transform(&mut self, entity: Entity) {
        unsafe { sys::mge_transform_remove(self.raw, entity.0) }
    }
    pub fn set_character_controller(
        &mut self,
        entity: Entity,
        controller: &CharacterController,
    ) -> Result<()> {
        let raw = sys::mge_character_controller {
            mode: controller.mode as i32,
            speed: controller.speed,
            jump_speed: controller.jump_speed,
            gravity: controller.gravity,
            is_grounded: controller.grounded,
        };
        check(unsafe { sys::mge_character_controller_set(self.raw, entity.0, &raw) })
    }
    pub fn character_controller(&self, entity: Entity) -> Option<CharacterController> {
        let mut raw: sys::mge_character_controller = unsafe { std::mem::zeroed() };
        let r = unsafe { sys::mge_character_controller_get(self.raw, entity.0, &mut raw) };
        (r == sys::MGE_OK).then_some(CharacterController {
            mode: if raw.mode == 1 {
                MoveMode::Fly
            } else {
                MoveMode::Walk
            },
            speed: raw.speed,
            jump_speed: raw.jump_speed,
            gravity: raw.gravity,
            grounded: raw.is_grounded,
        })
    }
    pub fn has_character_controller(&self, entity: Entity) -> bool {
        unsafe { sys::mge_character_controller_has(self.raw, entity.0) }
    }
    pub fn remove_character_controller(&mut self, entity: Entity) {
        unsafe { sys::mge_character_controller_remove(self.raw, entity.0) }
    }
    pub fn set_rigid_body(&mut self, entity: Entity, body: &RigidBody) -> Result<()> {
        let raw = sys::mge_rigid_body {
            velocity: body.velocity,
            mass: body.mass,
            restitution: body.restitution,
            gravity_scale: body.gravity_scale,
            use_gravity: body.use_gravity,
            is_kinematic: body.kinematic,
        };
        check(unsafe { sys::mge_rigid_body_set(self.raw, entity.0, &raw) })
    }
    pub fn rigid_body(&self, entity: Entity) -> Option<RigidBody> {
        let mut raw: sys::mge_rigid_body = unsafe { std::mem::zeroed() };
        let r = unsafe { sys::mge_rigid_body_get(self.raw, entity.0, &mut raw) };
        (r == sys::MGE_OK).then_some(RigidBody {
            velocity: raw.velocity,
            mass: raw.mass,
            restitution: raw.restitution,
            gravity_scale: raw.gravity_scale,
            use_gravity: raw.use_gravity,
            kinematic: raw.is_kinematic,
        })
    }
    pub fn has_rigid_body(&self, entity: Entity) -> bool {
        unsafe { sys::mge_rigid_body_has(self.raw, entity.0) }
    }
    pub fn remove_rigid_body(&mut self, entity: Entity) {
        unsafe { sys::mge_rigid_body_remove(self.raw, entity.0) }
    }

    // --- Tweens and events (#379) ---
    /// Starts a tween on the app clock: `on_update` gets the eased value every frame, `on_complete` runs once at
    /// the end (never for endless tweens). None when it can't start.
    pub fn tween(
        &mut self,
        tween: &Tween,
        on_update: impl FnMut(f32) + 'static,
        on_complete: Option<Box<dyn FnOnce()>>,
    ) -> Option<TweenId> {
        let update_key = callbacks::insert(callbacks::Callback::Value(Box::new(on_update)));
        let complete_key = on_complete.map(|f| {
            let mut f = Some(f);
            callbacks::insert(callbacks::Callback::Unit(Box::new(move || {
                if let Some(f) = f.take() {
                    f()
                }
            })))
        });
        let desc = sys::mge_tween_desc {
            struct_size: std::mem::size_of::<sys::mge_tween_desc>(),
            from: tween.from,
            to: tween.to,
            duration: tween.duration,
            delay: tween.delay,
            ease: tween.ease as _,
            plays: tween.plays,
            yoyo: tween.yoyo,
            unscaled: tween.unscaled,
            on_update: Some(callbacks::tween_update),
            on_complete: Some(callbacks::tween_complete),
            user_data: callbacks::pack(update_key, complete_key),
        };
        let id = unsafe { sys::mge_tween_play(self.raw, &desc) };
        if id == sys::MGE_INVALID_TWEEN {
            callbacks::remove(update_key);
            if let Some(k) = complete_key {
                callbacks::remove(k);
            }
            return None;
        }
        callbacks::track_tween(id, update_key, complete_key);
        Some(TweenId(id))
    }
    /// Stops a tween without completing it; false when it already ended.
    pub fn cancel_tween(&mut self, tween: TweenId) -> bool {
        let cancelled = unsafe { sys::mge_tween_cancel(self.raw, tween.0) };
        callbacks::untrack_tween(tween.0);
        cancelled
    }
    pub fn tween_active(&self, tween: TweenId) -> bool {
        unsafe { sys::mge_tween_is_active(self.raw, tween.0) }
    }
    pub fn tween_count(&self) -> usize {
        unsafe { sys::mge_tween_count(self.raw) }
    }
    /// Calls `handler(type, payload)` for events of `event_type` until [`App::unsubscribe`] or the app ends.
    pub fn subscribe(
        &mut self,
        event_type: u32,
        handler: impl FnMut(u32, &[u8]) + 'static,
    ) -> Option<Subscription> {
        let key = callbacks::insert(callbacks::Callback::Event(Box::new(handler)));
        let sub = unsafe {
            sys::mge_event_subscribe(
                self.raw,
                event_type,
                Some(callbacks::event),
                key as usize as *mut std::ffi::c_void,
            )
        };
        if sub == 0 {
            callbacks::remove(key);
            return None;
        }
        callbacks::track_subscription(sub, key);
        Some(Subscription(sub))
    }
    pub fn unsubscribe(&mut self, subscription: Subscription) -> bool {
        let removed = unsafe { sys::mge_event_unsubscribe(self.raw, subscription.0) };
        callbacks::untrack_subscription(subscription.0);
        removed
    }
    /// Queues an event (payload copied); delivered after `update`.
    pub fn emit(&mut self, event_type: u32, payload: &[u8]) {
        unsafe { sys::mge_event_emit(self.raw, event_type, payload.as_ptr().cast(), payload.len()) }
    }
    /// Delivers an event at once.
    pub fn publish(&mut self, event_type: u32, payload: &[u8]) {
        unsafe {
            sys::mge_event_publish(self.raw, event_type, payload.as_ptr().cast(), payload.len())
        }
    }

    // --- glTF models and animation (#377) ---
    /// The entity of a named node in the model instance rooted at `root`.
    pub fn find_node(&self, root: Entity, name: &str) -> Option<Entity> {
        let n = cstring(name);
        let e = unsafe { sys::mge_model_find_node(self.raw, root.0, n.as_ptr()) };
        (e != Entity::NULL.0).then_some(Entity(e))
    }
    /// Plays clip `clip` on every skinned or morphed node of an instance (its root) or on one node.
    pub fn play_animation(
        &mut self,
        entity: Entity,
        clip: i32,
        looping: bool,
        speed: f32,
    ) -> Result<()> {
        check(unsafe { sys::mge_animation_play(self.raw, entity.0, clip, looping, speed) })
    }
    /// Stops the clip and keeps the current pose.
    pub fn stop_animation(&mut self, entity: Entity) {
        unsafe { sys::mge_animation_stop(self.raw, entity.0) }
    }
    /// Seconds played by the entity's animation player.
    pub fn animation_time(&self, entity: Entity) -> f32 {
        unsafe { sys::mge_animation_time(self.raw, entity.0) }
    }
    /// Attaches a copy of the controller to an instance (root) or node.
    pub fn attach_animator(
        &mut self,
        entity: Entity,
        controller: &AnimatorController,
    ) -> Result<()> {
        check(unsafe { sys::mge_animator_attach(self.raw, entity.0, controller.raw) })
    }
    pub fn set_animator_float(&mut self, entity: Entity, name: &str, value: f32) {
        let n = cstring(name);
        unsafe { sys::mge_animator_set_float(self.raw, entity.0, n.as_ptr(), value) }
    }
    pub fn set_animator_bool(&mut self, entity: Entity, name: &str, value: bool) {
        let n = cstring(name);
        unsafe { sys::mge_animator_set_bool(self.raw, entity.0, n.as_ptr(), value) }
    }
    pub fn set_animator_trigger(&mut self, entity: Entity, name: &str) {
        let n = cstring(name);
        unsafe { sys::mge_animator_set_trigger(self.raw, entity.0, n.as_ptr()) }
    }
    /// Index of the animator's current state (`None` without an animator).
    pub fn animator_state(&self, entity: Entity) -> Option<i32> {
        let s = unsafe { sys::mge_animator_current_state(self.raw, entity.0) };
        (s >= 0).then_some(s)
    }
    pub fn animator_state_name(&self, entity: Entity) -> Option<String> {
        opt_string(unsafe { sys::mge_animator_current_state_name(self.raw, entity.0) })
    }
    pub fn animator_normalized_time(&self, entity: Entity) -> f32 {
        unsafe { sys::mge_animator_normalized_time(self.raw, entity.0) }
    }
    /// Events crossed during the last animator step.
    pub fn animator_events(&self, entity: Entity) -> Vec<String> {
        let count = unsafe { sys::mge_animator_event_count(self.raw, entity.0) };
        (0..count)
            .filter_map(|i| {
                opt_string(unsafe { sys::mge_animator_event_name(self.raw, entity.0, i) })
            })
            .collect()
    }

    // --- Audio ---
    pub fn play(&mut self, sound: &Sound, gain: f32, pan: f32) {
        unsafe { sys::mge_audio_play(self.raw, sound.raw, gain, pan) };
    }
    /// Plays a built-in song: "platformer", "night" or anything else for the sandbox ambient theme, crossfading
    /// over `fade_seconds` (no-op without audio).
    pub fn play_song(&mut self, name: &str, fade_seconds: f32) {
        let n = cstring(name);
        unsafe { sys::mge_audio_song_play(self.raw, n.as_ptr(), fade_seconds) }
    }
    pub fn stop_song(&mut self, fade_seconds: f32) {
        unsafe { sys::mge_audio_song_stop(self.raw, fade_seconds) }
    }
    pub fn set_master_volume(&mut self, volume: f32) {
        unsafe { sys::mge_audio_set_master_volume(self.raw, volume) }
    }
    pub fn set_sfx_volume(&mut self, volume: f32) {
        unsafe { sys::mge_audio_set_sfx_volume(self.raw, volume) }
    }
    pub fn set_music_volume(&mut self, volume: f32) {
        unsafe { sys::mge_audio_set_music_volume(self.raw, volume) }
    }
    pub fn set_muted(&mut self, muted: bool) {
        unsafe { sys::mge_audio_set_mute(self.raw, muted) }
    }
}

/// A GPU mesh; released on drop. `None` from the constructors when there is no GPU (headless).
pub struct Mesh {
    raw: *mut sys::mge_mesh,
}

impl Mesh {
    /// A mesh from positions (xyz per vertex) and triangle indices.
    pub fn upload(app: &mut App, positions: &[[f32; 3]], indices: &[u32]) -> Option<Mesh> {
        let raw = unsafe {
            sys::mge_mesh_upload(
                app.raw,
                positions.as_ptr().cast(),
                positions.len(),
                indices.as_ptr(),
                indices.len(),
            )
        };
        (!raw.is_null()).then_some(Mesh { raw })
    }
    /// An empty mesh whose shape changes every frame: see [`soft_body::update_mesh`].
    pub fn dynamic(app: &mut App) -> Option<Mesh> {
        let raw = unsafe { sys::mge_mesh_create_dynamic(app.raw) };
        (!raw.is_null()).then_some(Mesh { raw })
    }
    pub fn cube(app: &mut App, size: f32) -> Option<Mesh> {
        let raw = unsafe { sys::mge_mesh_create_cube(app.raw, size) };
        (!raw.is_null()).then_some(Mesh { raw })
    }
    pub fn sphere(app: &mut App, radius: f32, rings: i32, sectors: i32) -> Option<Mesh> {
        let raw = unsafe { sys::mge_mesh_create_sphere(app.raw, radius, rings, sectors) };
        (!raw.is_null()).then_some(Mesh { raw })
    }
    pub fn plane(app: &mut App, width: f32, depth: f32) -> Option<Mesh> {
        let raw = unsafe { sys::mge_mesh_create_plane(app.raw, width, depth) };
        (!raw.is_null()).then_some(Mesh { raw })
    }
    /// A plane with this many squares, such as for water with waves ([`App::draw_water`]).
    pub fn grid(app: &mut App, width: f32, depth: f32, columns: i32, rows: i32) -> Option<Mesh> {
        let raw = unsafe { sys::mge_mesh_create_grid(app.raw, width, depth, columns, rows) };
        (!raw.is_null()).then_some(Mesh { raw })
    }
    pub fn cylinder(app: &mut App, radius: f32, height: f32, sectors: i32) -> Option<Mesh> {
        let raw = unsafe { sys::mge_mesh_create_cylinder(app.raw, radius, height, sectors) };
        (!raw.is_null()).then_some(Mesh { raw })
    }
}

impl Drop for Mesh {
    fn drop(&mut self) {
        // SAFETY: created by the C API; inert (but still freed) after the app ended
        unsafe { sys::mge_mesh_destroy(self.raw) }
    }
}

/// An audio sample; released on drop.
pub struct Sound {
    raw: *mut sys::mge_audio_sample,
}

impl Sound {
    pub fn preset(app: &mut App, preset: SfxPreset, seed: u32) -> Option<Sound> {
        let p = match preset {
            SfxPreset::Jump => sys::MGE_SFX_JUMP,
            SfxPreset::Coin => sys::MGE_SFX_COIN,
            SfxPreset::Hurt => sys::MGE_SFX_HURT,
            SfxPreset::Explosion => sys::MGE_SFX_EXPLOSION,
            SfxPreset::PowerUp => sys::MGE_SFX_POWER_UP,
            SfxPreset::Click => sys::MGE_SFX_CLICK,
        };
        let raw = unsafe { sys::mge_audio_sfx_create_preset(app.raw, p, seed) };
        (!raw.is_null()).then_some(Sound { raw })
    }
    /// Frames of audio in the sample
    pub fn frames(&self) -> usize {
        unsafe { sys::mge_audio_sample_frame_count(self.raw) }
    }
}

impl Drop for Sound {
    fn drop(&mut self) {
        unsafe { sys::mge_audio_sample_destroy(self.raw) }
    }
}

/// A glTF model (`.gltf` / `.glb`); destroyed on drop together with its instances. Headless apps get the
/// node tree, skins and clips without GPU data.
pub struct Model {
    raw: *mut sys::mge_model,
}

impl Model {
    /// Loads through the asset root and packs (absolute paths as they are).
    pub fn load(app: &mut App, path: &str) -> Option<Model> {
        let p = cstring(path);
        let raw = unsafe { sys::mge_model_load(app.raw, p.as_ptr()) };
        (!raw.is_null()).then_some(Model { raw })
    }
    pub fn load_memory(app: &mut App, data: &[u8]) -> Option<Model> {
        let raw = unsafe { sys::mge_model_load_memory(app.raw, data.as_ptr().cast(), data.len()) };
        (!raw.is_null()).then_some(Model { raw })
    }
    pub fn node_count(&self) -> usize {
        unsafe { sys::mge_model_node_count(self.raw) }
    }
    pub fn mesh_count(&self) -> usize {
        unsafe { sys::mge_model_mesh_count(self.raw) }
    }
    /// Clips = the file's animations, in file order.
    pub fn clip_count(&self) -> i32 {
        unsafe { sys::mge_model_clip_count(self.raw) }
    }
    pub fn clip_name(&self, clip: i32) -> Option<String> {
        opt_string(unsafe { sys::mge_model_clip_name(self.raw, clip) })
    }
    pub fn clip_duration(&self, clip: i32) -> f32 {
        unsafe { sys::mge_model_clip_duration(self.raw, clip) }
    }
    pub fn find_clip(&self, name: &str) -> Option<i32> {
        let n = cstring(name);
        let clip = unsafe { sys::mge_model_find_clip(self.raw, n.as_ptr()) };
        (clip >= 0).then_some(clip)
    }
    /// Creates the model's entities under a new root entity (move it with [`App::set_transform`]).
    pub fn instantiate(&mut self, app: &mut App) -> Option<Entity> {
        let e = unsafe { sys::mge_model_instantiate(app.raw, self.raw) };
        (e != Entity::NULL.0).then_some(Entity(e))
    }
}

impl Drop for Model {
    fn drop(&mut self) {
        unsafe { sys::mge_model_destroy(self.raw) }
    }
}

/// Type of an [`AnimatorController`] parameter.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AnimatorParameter {
    Float,
    Bool,
    /// A bool that the transition using it resets
    Trigger,
}

/// Condition of an animator transition.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AnimatorCondition {
    /// float > threshold
    Greater,
    /// float < threshold
    Less,
    /// bool or trigger set
    IsTrue,
    IsFalse,
}

/// A state machine of clips (one layer), built once and attached to instances with
/// [`App::attach_animator`]; freed on drop.
pub struct AnimatorController {
    raw: *mut sys::mge_animator_controller,
}

impl Default for AnimatorController {
    fn default() -> Self {
        Self::new()
    }
}

impl AnimatorController {
    pub fn new() -> Self {
        Self {
            raw: unsafe { sys::mge_animator_controller_create() },
        }
    }
    pub fn add_parameter(&mut self, name: &str, kind: AnimatorParameter) -> Result<()> {
        let n = cstring(name);
        let t = match kind {
            AnimatorParameter::Float => sys::MGE_ANIMATOR_FLOAT,
            AnimatorParameter::Bool => sys::MGE_ANIMATOR_BOOL,
            AnimatorParameter::Trigger => sys::MGE_ANIMATOR_TRIGGER,
        };
        check(unsafe { sys::mge_animator_add_parameter(self.raw, n.as_ptr(), t) })
    }
    /// Returns the state index (the first state is the default). `duration` = the clip's length.
    pub fn add_state(
        &mut self,
        name: &str,
        clip: i32,
        duration: f32,
        speed: f32,
        looping: bool,
    ) -> Option<i32> {
        let n = cstring(name);
        let s = unsafe {
            sys::mge_animator_add_state(self.raw, n.as_ptr(), clip, duration, speed, looping)
        };
        (s >= 0).then_some(s)
    }
    /// A named event `time` seconds into the state, reported once per crossing.
    pub fn add_event(&mut self, state: i32, time: f32, name: &str) -> Result<()> {
        let n = cstring(name);
        check(unsafe { sys::mge_animator_add_event(self.raw, state, time, n.as_ptr()) })
    }
    pub fn set_default_state(&mut self, state: i32) -> Result<()> {
        check(unsafe { sys::mge_animator_set_default_state(self.raw, state) })
    }
    /// `from = None` = any state; `duration` = crossfade seconds; `exit_time` = normalized time to wait for.
    pub fn add_transition(
        &mut self,
        from: Option<i32>,
        to: i32,
        duration: f32,
        exit_time: Option<f32>,
    ) -> Option<i32> {
        let t = unsafe {
            sys::mge_animator_add_transition(
                self.raw,
                from.unwrap_or(-1),
                to,
                duration,
                exit_time.unwrap_or(-1.0),
            )
        };
        (t >= 0).then_some(t)
    }
    pub fn add_condition(
        &mut self,
        transition: i32,
        parameter: &str,
        condition: AnimatorCondition,
        threshold: f32,
    ) -> Result<()> {
        let p = cstring(parameter);
        let op = match condition {
            AnimatorCondition::Greater => sys::MGE_ANIMATOR_GREATER,
            AnimatorCondition::Less => sys::MGE_ANIMATOR_LESS,
            AnimatorCondition::IsTrue => sys::MGE_ANIMATOR_IS_TRUE,
            AnimatorCondition::IsFalse => sys::MGE_ANIMATOR_IS_FALSE,
        };
        check(unsafe {
            sys::mge_animator_add_condition(self.raw, transition, p.as_ptr(), op, threshold)
        })
    }
}

impl Drop for AnimatorController {
    fn drop(&mut self) {
        unsafe { sys::mge_animator_controller_destroy(self.raw) }
    }
}

/// Mounts an asset pack (`mge pack`); every loader reads mounted packs first. The last mounted wins.
pub fn mount_asset_pack(path: &str) -> Result<()> {
    let p = cstring(path);
    check(unsafe { sys::mge_asset_pack_mount(p.as_ptr()) })
}
pub fn unmount_asset_packs() {
    unsafe { sys::mge_asset_packs_unmount_all() }
}
/// In a mounted pack or under the asset root.
pub fn asset_exists(path: &str) -> bool {
    let p = cstring(path);
    unsafe { sys::mge_asset_exists(p.as_ptr()) }
}

/// Loading state of an asynchronous asset.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AssetState {
    Loading,
    Ready,
    Failed,
}

/// Progress of the asynchronous loads ([`App::asset_progress`]).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct AssetProgress {
    pub requested: u32,
    /// Finished, ready or failed
    pub completed: u32,
    pub failed: u32,
    /// completed / requested (1 when nothing was requested)
    pub fraction: f32,
}

/// A GPU texture; released on drop. `None` from the constructors when it can't be created.
#[derive(Debug)]
pub struct Texture {
    raw: *mut sys::mge_texture,
}

impl Texture {
    /// A PNG / JPG / … file relative to the asset root (or absolute).
    pub fn load(app: &mut App, path: &str) -> Option<Texture> {
        let p = cstring(path);
        let raw = unsafe { sys::mge_texture_load(app.raw, p.as_ptr()) };
        (!raw.is_null()).then_some(Texture { raw })
    }
    /// Returns at once; decoded on a worker and uploaded later ([`Texture::state`]).
    pub fn load_async(app: &mut App, path: &str) -> Option<Texture> {
        let p = cstring(path);
        let raw = unsafe { sys::mge_texture_load_async(app.raw, p.as_ptr()) };
        (!raw.is_null()).then_some(Texture { raw })
    }
    /// From RGBA8 pixels, rows top to bottom (`pixels.len()` must be `width * height * 4`).
    pub fn from_rgba(app: &mut App, width: i32, height: i32, pixels: &[u8]) -> Option<Texture> {
        if width <= 0 || height <= 0 || pixels.len() != width as usize * height as usize * 4 {
            return None;
        }
        let raw = unsafe { sys::mge_texture_create_rgba(app.raw, width, height, pixels.as_ptr()) };
        (!raw.is_null()).then_some(Texture { raw })
    }
    /// One that [views](views::View) draw into, for meshes and [`App::image`]. It is black until the first frame
    /// that draws it, and what is drawn into it shows its image of the frame before. `mipmaps`: for one that is
    /// seen from far away.
    pub fn render(app: &mut App, width: i32, height: i32, mipmaps: bool) -> Option<Texture> {
        let raw = unsafe { sys::mge_render_texture_create(app.raw, width, height, mipmaps) };
        (!raw.is_null()).then_some(Texture { raw })
    }
    pub fn state(&self) -> AssetState {
        match unsafe { sys::mge_texture_state(self.raw) } {
            sys::MGE_ASSET_READY => AssetState::Ready,
            sys::MGE_ASSET_FAILED => AssetState::Failed,
            _ => AssetState::Loading,
        }
    }
    pub fn size(&self) -> (i32, i32) {
        let (mut w, mut h) = (0, 0);
        unsafe { sys::mge_texture_size(self.raw, &mut w, &mut h) };
        (w, h)
    }
}

impl Drop for Texture {
    fn drop(&mut self) {
        unsafe { sys::mge_texture_destroy(self.raw) }
    }
}

/// Tone mapping of the post-processing chain.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Tonemap {
    None,
    Aces,
    AgX,
}

/// Screen-space anti-aliasing.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Antialiasing {
    None,
    Fxaa,
    Smaa,
    /// Averages the last frames: also quiets what flickers. FXAA with several window views
    Taa,
}

/// Post-processing settings ([`App::set_post`]); `Default` = every effect off.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PostSettings {
    pub bloom: bool,
    pub bloom_threshold: f32,
    pub bloom_intensity: f32,
    pub tonemap: Tonemap,
    pub exposure: f32,
    pub antialiasing: Antialiasing,
    /// 0 = off … 1 = black corners
    pub vignette: f32,
    pub saturation: f32,
    pub contrast: f32,
    /// < 1 renders smaller and upscales (pixelated look)
    pub render_scale: f32,
    /// 0 = off, 0.5 = the shutter is open half of the frame, as in films
    pub motion_blur: f32,
}

impl Default for PostSettings {
    fn default() -> Self {
        let mut raw: sys::mge_post_settings = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_post_settings_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

impl PostSettings {
    /// Bloom, ACES, FXAA and a soft vignette.
    pub fn modern() -> Self {
        let mut raw: sys::mge_post_settings = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_post_settings_modern(&mut raw) };
        Self::from_raw(&raw)
    }
    fn from_raw(raw: &sys::mge_post_settings) -> Self {
        Self {
            bloom: raw.bloom,
            bloom_threshold: raw.bloom_threshold,
            bloom_intensity: raw.bloom_intensity,
            tonemap: match raw.tonemap {
                sys::MGE_TONEMAP_ACES => Tonemap::Aces,
                sys::MGE_TONEMAP_AGX => Tonemap::AgX,
                _ => Tonemap::None,
            },
            exposure: raw.exposure,
            antialiasing: match raw.antialiasing {
                sys::MGE_AA_FXAA => Antialiasing::Fxaa,
                sys::MGE_AA_SMAA => Antialiasing::Smaa,
                sys::MGE_AA_TAA => Antialiasing::Taa,
                _ => Antialiasing::None,
            },
            vignette: raw.vignette,
            saturation: raw.saturation,
            contrast: raw.contrast,
            render_scale: raw.render_scale,
            motion_blur: raw.motion_blur,
        }
    }
    fn to_raw(self) -> sys::mge_post_settings {
        sys::mge_post_settings {
            struct_size: std::mem::size_of::<sys::mge_post_settings>(),
            bloom: self.bloom,
            bloom_threshold: self.bloom_threshold,
            bloom_intensity: self.bloom_intensity,
            tonemap: match self.tonemap {
                Tonemap::None => sys::MGE_TONEMAP_NONE,
                Tonemap::Aces => sys::MGE_TONEMAP_ACES,
                Tonemap::AgX => sys::MGE_TONEMAP_AGX,
            },
            exposure: self.exposure,
            antialiasing: match self.antialiasing {
                Antialiasing::None => sys::MGE_AA_NONE,
                Antialiasing::Fxaa => sys::MGE_AA_FXAA,
                Antialiasing::Smaa => sys::MGE_AA_SMAA,
                Antialiasing::Taa => sys::MGE_AA_TAA,
            },
            vignette: self.vignette,
            saturation: self.saturation,
            contrast: self.contrast,
            render_scale: self.render_scale,
            motion_blur: self.motion_blur,
        }
    }
}

/// A point light component, lit at its entity's Transform.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PointLight {
    pub color: [f32; 3],
    pub intensity: f32,
    /// Light reaches 0 here
    pub range: f32,
    pub enabled: bool,
    pub cast_shadow: bool,
}

impl Default for PointLight {
    fn default() -> Self {
        let mut raw: sys::mge_point_light = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_point_light_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

impl PointLight {
    fn from_raw(raw: &sys::mge_point_light) -> Self {
        Self {
            color: raw.color,
            intensity: raw.intensity,
            range: raw.range,
            enabled: raw.enabled,
            cast_shadow: raw.cast_shadow,
        }
    }
    fn to_raw(self) -> sys::mge_point_light {
        sys::mge_point_light {
            color: self.color,
            intensity: self.intensity,
            range: self.range,
            enabled: self.enabled,
            cast_shadow: self.cast_shadow,
        }
    }
}

/// What a [`Decal`] looks like, for [`App::set_decal_material`].
#[derive(Clone, Copy)]
pub struct DecalMaterial<'a> {
    /// Its alpha says where there is something
    pub albedo: Option<&'a Texture>,
    pub normal: Option<&'a Texture>,
    /// g: roughness, b: metallic; times the next two
    pub metallic_roughness: Option<&'a Texture>,
    pub roughness: f32,
    pub metallic: f32,
    pub normal_scale: f32,
    /// 0: changes only the normal and the roughness
    pub albedo_strength: f32,
    /// How much of the colour shines by itself
    pub emissive: f32,
}

impl Default for DecalMaterial<'_> {
    fn default() -> Self {
        let mut raw: sys::mge_decal_material = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_decal_material_default(&mut raw) };
        Self {
            albedo: None,
            normal: None,
            metallic_roughness: None,
            roughness: raw.roughness,
            metallic: raw.metallic,
            normal_scale: raw.normal_scale,
            albedo_strength: raw.albedo_strength,
            emissive: raw.emissive,
        }
    }
}

/// A component: a picture projected onto the surfaces in a box around its entity's Transform, looking along
/// its +Z.
#[derive(Debug, Clone, PartialEq)]
pub struct Decal {
    /// Of [`App::set_decal_material`]
    pub material: String,
    /// Width, height, and depth of what it covers
    pub size: [f32; 3],
    /// Times that of the material; the last one is the opacity
    pub color: [f32; 4],
    /// Surfaces turned away by more degrees than this don't get it. 180: all do
    pub max_angle: f32,
    /// Higher ones cover lower ones; at the same order, newer ones
    pub order: i32,
    /// Seconds until the entity is destroyed; 0 = never
    pub lifetime: f32,
    /// Of those, how many it takes to disappear
    pub fade: f32,
    /// Grows by itself
    pub age: f32,
    pub enabled: bool,
}

impl Default for Decal {
    fn default() -> Self {
        let mut raw: sys::mge_decal = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_decal_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

impl Decal {
    pub fn new(material: &str, size: [f32; 3]) -> Self {
        Self {
            material: material.to_owned(),
            size,
            ..Self::default()
        }
    }
    fn from_raw(raw: &sys::mge_decal) -> Self {
        Self {
            material: unsafe { CStr::from_ptr(raw.material) }
                .to_string_lossy()
                .into_owned(),
            size: raw.size,
            color: raw.color,
            max_angle: raw.max_angle,
            order: raw.order,
            lifetime: raw.lifetime,
            fade: raw.fade,
            age: raw.age,
            enabled: raw.enabled,
        }
    }
    fn to_raw(&self, material: &CStr) -> sys::mge_decal {
        sys::mge_decal {
            material: material.as_ptr(),
            size: self.size,
            color: self.color,
            max_angle: self.max_angle,
            order: self.order,
            lifetime: self.lifetime,
            fade: self.fade,
            age: self.age,
            enabled: self.enabled,
        }
    }
}

/// A spot light component; shines along its entity's rotated -Z.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SpotLight {
    pub color: [f32; 3],
    pub intensity: f32,
    pub range: f32,
    /// Degrees from the axis: full intensity inside
    pub inner_angle: f32,
    /// Fades to 0 here
    pub outer_angle: f32,
    pub enabled: bool,
    pub cast_shadow: bool,
}

impl Default for SpotLight {
    fn default() -> Self {
        let mut raw: sys::mge_spot_light = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_spot_light_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

impl SpotLight {
    fn from_raw(raw: &sys::mge_spot_light) -> Self {
        Self {
            color: raw.color,
            intensity: raw.intensity,
            range: raw.range,
            inner_angle: raw.inner_angle,
            outer_angle: raw.outer_angle,
            enabled: raw.enabled,
            cast_shadow: raw.cast_shadow,
        }
    }
    fn to_raw(self) -> sys::mge_spot_light {
        sys::mge_spot_light {
            color: self.color,
            intensity: self.intensity,
            range: self.range,
            inner_angle: self.inner_angle,
            outer_angle: self.outer_angle,
            enabled: self.enabled,
            cast_shadow: self.cast_shadow,
        }
    }
}

/// Cascaded sun shadows ([`App::set_shadows`]); `Default` = enabled with the engine defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ShadowSettings {
    pub enabled: bool,
    /// Per cascade
    pub resolution: u32,
    /// 1–4
    pub cascade_count: i32,
    pub max_distance: f32,
    pub depth_bias: f32,
    /// In shadow texels
    pub normal_offset: f32,
    /// Shadow-casting point/spot lights that get atlas tiles
    pub local_lights: i32,
}

impl Default for ShadowSettings {
    fn default() -> Self {
        let mut raw: sys::mge_shadow_settings = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_shadow_settings_default(&mut raw) };
        Self {
            enabled: raw.enabled,
            resolution: raw.resolution,
            cascade_count: raw.cascade_count,
            max_distance: raw.max_distance,
            depth_bias: raw.depth_bias,
            normal_offset: raw.normal_offset,
            local_lights: raw.local_lights,
        }
    }
}

impl ShadowSettings {
    fn to_raw(self) -> sys::mge_shadow_settings {
        sys::mge_shadow_settings {
            struct_size: std::mem::size_of::<sys::mge_shadow_settings>(),
            enabled: self.enabled,
            resolution: self.resolution,
            cascade_count: self.cascade_count,
            max_distance: self.max_distance,
            depth_bias: self.depth_bias,
            normal_offset: self.normal_offset,
            local_lights: self.local_lights,
        }
    }
}

/// Localized string tables from CSV (`key,en,es,…`); headless, no app needed.
pub struct Localization {
    raw: *mut sys::mge_localization,
}

impl Default for Localization {
    fn default() -> Self {
        Self::new()
    }
}

impl Localization {
    pub fn new() -> Self {
        Self {
            raw: unsafe { sys::mge_localization_create() },
        }
    }
    /// Adds the CSV's languages and keys (later loads override).
    pub fn load_csv(&mut self, csv: &str) -> Result<()> {
        let c = cstring(csv);
        if unsafe { sys::mge_localization_load_csv(self.raw, c.as_ptr()) } {
            Ok(())
        } else {
            Err(last_error(sys::MGE_ERROR))
        }
    }
    /// Path relative to the asset root (or absolute); asset packs first.
    pub fn load_csv_file(&mut self, path: &str) -> Result<()> {
        let p = cstring(path);
        if unsafe { sys::mge_localization_load_csv_file(self.raw, p.as_ptr()) } {
            Ok(())
        } else {
            Err(last_error(sys::MGE_ERROR))
        }
    }
    pub fn set_language(&mut self, language: &str) {
        let l = cstring(language);
        unsafe { sys::mge_localization_set_language(self.raw, l.as_ptr()) }
    }
    pub fn language(&self) -> String {
        opt_string(unsafe { sys::mge_localization_language(self.raw) }).unwrap_or_default()
    }
    /// Text in the current language, else the fallback language ("en"), else the key itself.
    pub fn tr(&mut self, key: &str) -> String {
        let k = cstring(key);
        opt_string(unsafe { sys::mge_tr(self.raw, k.as_ptr()) }).unwrap_or_default()
    }
    /// `key.one` / `key.few` / `key.other`… for `count`; `{n}` is replaced by it.
    pub fn tr_plural(&mut self, key: &str, count: i64) -> String {
        let k = cstring(key);
        opt_string(unsafe { sys::mge_tr_plural(self.raw, k.as_ptr(), count) }).unwrap_or_default()
    }
}

impl Drop for Localization {
    fn drop(&mut self) {
        unsafe { sys::mge_localization_destroy(self.raw) }
    }
}

/// What [`Dialogue::advance`] stopped at.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DialogueStep {
    Line,
    Options,
    Command,
    End,
}

impl DialogueStep {
    fn from_raw(raw: sys::mge_dialogue_step) -> Self {
        match raw {
            sys::MGE_DIALOGUE_LINE => DialogueStep::Line,
            sys::MGE_DIALOGUE_OPTIONS => DialogueStep::Options,
            sys::MGE_DIALOGUE_COMMAND => DialogueStep::Command,
            _ => DialogueStep::End,
        }
    }
}

/// A Yarn Spinner subset dialogue (ADR 0009); headless. Borrows its [`Localization`] for `'a`.
pub struct Dialogue<'a> {
    raw: *mut sys::mge_dialogue,
    _loc: PhantomData<&'a Localization>,
}

impl<'a> Dialogue<'a> {
    /// Parses a script; the error message says `line N: …`.
    pub fn new(script: &str) -> Result<Self> {
        let s = cstring(script);
        Self::wrap(unsafe { sys::mge_dialogue_create(s.as_ptr()) })
    }
    /// The same from a file under the asset root (asset packs first).
    pub fn load(path: &str) -> Result<Self> {
        let p = cstring(path);
        Self::wrap(unsafe { sys::mge_dialogue_load(p.as_ptr()) })
    }
    fn wrap(raw: *mut sys::mge_dialogue) -> Result<Self> {
        if raw.is_null() {
            Err(last_error(sys::MGE_ERROR))
        } else {
            Ok(Self {
                raw,
                _loc: PhantomData,
            })
        }
    }
    pub fn has_node(&self, node: &str) -> bool {
        let n = cstring(node);
        unsafe { sys::mge_dialogue_has_node(self.raw, n.as_ptr()) }
    }
    /// Starts at a node (variables are kept); false if it does not exist.
    pub fn start(&mut self, node: &str) -> bool {
        let n = cstring(node);
        unsafe { sys::mge_dialogue_start(self.raw, n.as_ptr()) }
    }
    pub fn advance(&mut self) -> DialogueStep {
        DialogueStep::from_raw(unsafe { sys::mge_dialogue_advance(self.raw) })
    }
    pub fn current_step(&self) -> DialogueStep {
        DialogueStep::from_raw(unsafe { sys::mge_dialogue_current_step(self.raw) })
    }
    pub fn line_text(&mut self) -> String {
        opt_string(unsafe { sys::mge_dialogue_line_text(self.raw) }).unwrap_or_default()
    }
    /// "" for narration.
    pub fn line_speaker(&mut self) -> String {
        opt_string(unsafe { sys::mge_dialogue_line_speaker(self.raw) }).unwrap_or_default()
    }
    /// From `#line:id`, or "".
    pub fn line_id(&mut self) -> String {
        opt_string(unsafe { sys::mge_dialogue_line_id(self.raw) }).unwrap_or_default()
    }
    pub fn option_count(&self) -> usize {
        unsafe { sys::mge_dialogue_option_count(self.raw) }
    }
    pub fn option_text(&mut self, index: usize) -> String {
        opt_string(unsafe { sys::mge_dialogue_option_text(self.raw, index) }).unwrap_or_default()
    }
    /// False when the option's `<<if>>` failed.
    pub fn option_available(&self, index: usize) -> bool {
        unsafe { sys::mge_dialogue_option_available(self.raw, index) }
    }
    pub fn choose(&mut self, index: usize) -> Result<()> {
        check(unsafe { sys::mge_dialogue_choose(self.raw, index) })
    }
    /// A `<<command args>>` for the game.
    pub fn command_name(&mut self) -> String {
        opt_string(unsafe { sys::mge_dialogue_command_name(self.raw) }).unwrap_or_default()
    }
    /// The command's arguments (split on spaces, quotes kept together).
    pub fn command_args(&mut self) -> Vec<String> {
        let n = unsafe { sys::mge_dialogue_command_arg_count(self.raw) };
        (0..n)
            .map(|i| {
                opt_string(unsafe { sys::mge_dialogue_command_arg(self.raw, i) })
                    .unwrap_or_default()
            })
            .collect()
    }
    /// Variables are named without the `$`.
    pub fn set_number(&mut self, variable: &str, value: f64) {
        let v = cstring(variable);
        unsafe { sys::mge_dialogue_set_number(self.raw, v.as_ptr(), value) }
    }
    pub fn set_bool(&mut self, variable: &str, value: bool) {
        let v = cstring(variable);
        unsafe { sys::mge_dialogue_set_bool(self.raw, v.as_ptr(), value) }
    }
    pub fn set_string(&mut self, variable: &str, value: &str) {
        let (v, s) = (cstring(variable), cstring(value));
        unsafe { sys::mge_dialogue_set_string(self.raw, v.as_ptr(), s.as_ptr()) }
    }
    pub fn number(&self, variable: &str) -> f64 {
        let v = cstring(variable);
        unsafe { sys::mge_dialogue_get_number(self.raw, v.as_ptr()) }
    }
    pub fn bool(&self, variable: &str) -> bool {
        let v = cstring(variable);
        unsafe { sys::mge_dialogue_get_bool(self.raw, v.as_ptr()) }
    }
    pub fn string(&mut self, variable: &str) -> String {
        let v = cstring(variable);
        opt_string(unsafe { sys::mge_dialogue_get_string(self.raw, v.as_ptr()) })
            .unwrap_or_default()
    }
    pub fn visit_count(&self, node: &str) -> i32 {
        let n = cstring(node);
        unsafe { sys::mge_dialogue_visit_count(self.raw, n.as_ptr()) }
    }
    /// Lines and options with a `#line:id` are looked up in `loc` (`None` turns it off).
    pub fn set_localization(&mut self, loc: Option<&'a Localization>) {
        let raw = loc.map_or(std::ptr::null(), |l| l.raw as *const _);
        unsafe { sys::mge_dialogue_set_localization(self.raw, raw) }
    }
    /// Mid-conversation state as JSON (node, position, variables, visits).
    pub fn save(&mut self) -> String {
        opt_string(unsafe { sys::mge_dialogue_save(self.raw) }).unwrap_or_default()
    }
    /// Re-presents the saved line or options; false (state unchanged) when it doesn't match the script.
    pub fn restore(&mut self, json: &str) -> bool {
        let j = cstring(json);
        unsafe { sys::mge_dialogue_restore(self.raw, j.as_ptr()) }
    }
}

impl Drop for Dialogue<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_dialogue_destroy(self.raw) }
    }
}

/// Where an anchored UI panel sits on the screen.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum UiAnchor {
    TopLeft = 0,
    Top,
    TopRight,
    Left,
    Center,
    Right,
    BottomLeft,
    Bottom,
    BottomRight,
}

/// A camera component (projection only; the view comes from the entity's Transform).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Camera {
    /// Radians
    pub fov_y: f32,
    pub near_plane: f32,
    pub far_plane: f32,
    pub orthographic: bool,
    /// Half the view height in orthographic mode
    pub ortho_size: f32,
}

impl Default for Camera {
    fn default() -> Self {
        Self {
            fov_y: 60f32.to_radians(),
            near_plane: 0.1,
            far_plane: 1000.0,
            orthographic: false,
            ortho_size: 10.0,
        }
    }
}

/// Built-in particle effects.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum ParticlePreset {
    Sparks = 0,
    Fire = 1,
    Smoke = 2,
    Explosion = 3,
    Rain = 4,
}

/// Where particles are born.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum ParticleShape {
    Point = 0,
    Sphere = 1,
    Cone = 2,
    Box = 3,
}

/// Emitter settings; start from [`ParticleParams::preset`] and tweak.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ParticleParams {
    /// Pool size
    pub capacity: u32,
    /// Particles per second
    pub rate: f32,
    pub burst_count: i32,
    /// 0 = burst once
    pub burst_interval: f32,
    /// <= 0 = forever
    pub duration: f32,
    pub looping: bool,
    pub shape: ParticleShape,
    pub direction: [f32; 3],
    /// Degrees
    pub cone_angle: f32,
    pub radius: f32,
    pub box_half_extents: [f32; 3],
    pub life: (f32, f32),
    pub speed: (f32, f32),
    pub size: (f32, f32),
    pub gravity: [f32; 3],
    /// Fraction of velocity lost per second
    pub drag: f32,
    pub color_start: [f32; 4],
    pub color_end: [f32; 4],
    /// Size multiplier at the end of life
    pub size_end: f32,
    pub additive: bool,
    pub seed: u64,
    /// Simulated on the GPU, for tens or hundreds of thousands (without one: on the CPU as usual)
    pub gpu: bool,
    /// On the GPU: with what the camera sees; what it doesn't see isn't there
    pub collide: bool,
    /// A particle ends where it hits, like a drop of rain
    pub collide_dies: bool,
    /// How much of the speed towards the surface comes back
    pub collide_bounce: f32,
    /// How much of the speed along the surface is lost
    pub collide_friction: f32,
    /// World units: a surface that moves takes along particles this far behind it
    pub collide_thickness: f32,
}

impl ParticleParams {
    pub fn preset(preset: ParticlePreset) -> Self {
        let mut r: sys::mge_particle_params = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_particle_params_preset(&mut r, preset as _) };
        Self {
            capacity: r.capacity,
            rate: r.rate,
            burst_count: r.burst_count,
            burst_interval: r.burst_interval,
            duration: r.duration,
            looping: r.loop_,
            shape: match r.shape {
                sys::MGE_PARTICLE_SHAPE_SPHERE => ParticleShape::Sphere,
                sys::MGE_PARTICLE_SHAPE_CONE => ParticleShape::Cone,
                sys::MGE_PARTICLE_SHAPE_BOX => ParticleShape::Box,
                _ => ParticleShape::Point,
            },
            direction: r.direction,
            cone_angle: r.cone_angle,
            radius: r.radius,
            box_half_extents: r.box_half_extents,
            life: (r.life_min, r.life_max),
            speed: (r.speed_min, r.speed_max),
            size: (r.size_min, r.size_max),
            gravity: r.gravity,
            drag: r.drag,
            color_start: r.color_start,
            color_end: r.color_end,
            size_end: r.size_end,
            additive: r.additive,
            seed: r.seed,
            gpu: r.gpu,
            collide: r.collide,
            collide_dies: r.collide_dies,
            collide_bounce: r.collide_bounce,
            collide_friction: r.collide_friction,
            collide_thickness: r.collide_thickness,
        }
    }
    fn to_raw(self) -> sys::mge_particle_params {
        sys::mge_particle_params {
            struct_size: std::mem::size_of::<sys::mge_particle_params>(),
            capacity: self.capacity,
            rate: self.rate,
            burst_count: self.burst_count,
            burst_interval: self.burst_interval,
            duration: self.duration,
            loop_: self.looping,
            shape: self.shape as _,
            direction: self.direction,
            cone_angle: self.cone_angle,
            radius: self.radius,
            box_half_extents: self.box_half_extents,
            life_min: self.life.0,
            life_max: self.life.1,
            speed_min: self.speed.0,
            speed_max: self.speed.1,
            size_min: self.size.0,
            size_max: self.size.1,
            gravity: self.gravity,
            drag: self.drag,
            color_start: self.color_start,
            color_end: self.color_end,
            size_end: self.size_end,
            additive: self.additive,
            seed: self.seed,
            gpu: self.gpu,
            collide: self.collide,
            collide_dies: self.collide_dies,
            collide_bounce: self.collide_bounce,
            collide_friction: self.collide_friction,
            collide_thickness: self.collide_thickness,
        }
    }
}

/// A particle emitter stepped and drawn by the app; destroyed on drop. After the app shuts down it is inert.
pub struct ParticleEmitter {
    raw: *mut sys::mge_particle_emitter,
}

impl ParticleEmitter {
    pub fn new(app: &mut App, params: &ParticleParams) -> Option<Self> {
        let raw_params = params.to_raw();
        let raw = unsafe { sys::mge_particles_create(app.raw, &raw_params) };
        (!raw.is_null()).then_some(Self { raw })
    }
    pub fn preset(app: &mut App, preset: ParticlePreset) -> Option<Self> {
        let raw = unsafe { sys::mge_particles_create_preset(app.raw, preset as _) };
        (!raw.is_null()).then_some(Self { raw })
    }
    /// Emits from a fixed position (detaches from an entity).
    pub fn set_position(&mut self, position: [f32; 3]) {
        unsafe { sys::mge_particles_set_position(self.raw, position.as_ptr()) }
    }
    /// Follows an entity's Transform (`None` detaches).
    pub fn attach(&mut self, entity: Option<Entity>) {
        let e = entity.unwrap_or(Entity::NULL).0;
        unsafe { sys::mge_particles_attach(self.raw, e) }
    }
    pub fn burst(&mut self, count: i32) {
        unsafe { sys::mge_particles_burst(self.raw, count) }
    }
    pub fn play(&mut self) {
        unsafe { sys::mge_particles_play(self.raw) }
    }
    /// Stops emitting; living particles finish.
    pub fn stop(&mut self) {
        unsafe { sys::mge_particles_stop(self.raw) }
    }
    /// On the GPU: at most
    pub fn alive(&self) -> usize {
        unsafe { sys::mge_particles_alive(self.raw) }
    }
    /// Emission over and every particle dead.
    pub fn finished(&self) -> bool {
        unsafe { sys::mge_particles_finished(self.raw) }
    }
}

impl Drop for ParticleEmitter {
    fn drop(&mut self) {
        unsafe { sys::mge_particles_destroy(self.raw) }
    }
}

/// Orbit/follow camera settings; `Default` = the engine defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ThirdPersonConfig {
    pub pivot_offset: [f32; 3],
    pub distance: f32,
    pub min_distance: f32,
    pub max_distance: f32,
    /// Degrees
    pub min_pitch: f32,
    pub max_pitch: f32,
    /// Degrees per look unit
    pub sensitivity: f32,
    /// 1/s; <= 0 snaps
    pub follow_smoothing: f32,
    pub rotation_smoothing: f32,
    pub invert_y: bool,
}

impl Default for ThirdPersonConfig {
    fn default() -> Self {
        let mut r: sys::mge_third_person_config = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_third_person_config_default(&mut r) };
        Self {
            pivot_offset: r.pivot_offset,
            distance: r.distance,
            min_distance: r.min_distance,
            max_distance: r.max_distance,
            min_pitch: r.min_pitch,
            max_pitch: r.max_pitch,
            sensitivity: r.sensitivity,
            follow_smoothing: r.follow_smoothing,
            rotation_smoothing: r.rotation_smoothing,
            invert_y: r.invert_y,
        }
    }
}

/// A third-person camera rig (headless math); drive the app camera with [`ThirdPersonCamera::apply`].
pub struct ThirdPersonCamera {
    raw: *mut sys::mge_third_person_camera,
}

impl ThirdPersonCamera {
    /// yaw -90 looks towards -Z.
    pub fn new(config: &ThirdPersonConfig, yaw_degrees: f32, pitch_degrees: f32) -> Self {
        let c = config;
        let raw_config = sys::mge_third_person_config {
            struct_size: std::mem::size_of::<sys::mge_third_person_config>(),
            pivot_offset: c.pivot_offset,
            distance: c.distance,
            min_distance: c.min_distance,
            max_distance: c.max_distance,
            min_pitch: c.min_pitch,
            max_pitch: c.max_pitch,
            sensitivity: c.sensitivity,
            follow_smoothing: c.follow_smoothing,
            rotation_smoothing: c.rotation_smoothing,
            invert_y: c.invert_y,
        };
        let raw =
            unsafe { sys::mge_third_person_camera_create(&raw_config, yaw_degrees, pitch_degrees) };
        assert!(!raw.is_null(), "mge_third_person_camera_create failed");
        Self { raw }
    }
    /// Follows `target` with look deltas (e.g. mouse pixels) and zoom (+ in). dt <= 0 freezes it.
    pub fn update(&mut self, dt: f32, target: [f32; 3], look: [f32; 2], zoom: f32) {
        unsafe {
            sys::mge_third_person_camera_update(
                self.raw,
                dt,
                target.as_ptr(),
                look[0],
                look[1],
                zoom,
            )
        }
    }
    pub fn snap(&mut self, target: [f32; 3]) {
        unsafe { sys::mge_third_person_camera_snap(self.raw, target.as_ptr()) }
    }
    pub fn position(&self) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_third_person_camera_position(self.raw, out.as_mut_ptr()) };
        out
    }
    /// Horizontal forward on XZ (move the character relative to the view).
    pub fn flat_forward(&self) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_third_person_camera_flat_forward(self.raw, out.as_mut_ptr()) };
        out
    }
    pub fn right(&self) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_third_person_camera_right(self.raw, out.as_mut_ptr()) };
        out
    }
    /// Column-major view matrix.
    pub fn view(&self) -> [f32; 16] {
        let mut out = [0.0; 16];
        unsafe { sys::mge_third_person_camera_view(self.raw, out.as_mut_ptr()) };
        out
    }
    /// Sets the app's view matrix and optionally an entity's Transform.
    pub fn apply(&self, app: &mut App, entity: Option<Entity>) {
        let e = entity.unwrap_or(Entity::NULL).0;
        unsafe { sys::mge_third_person_camera_apply(self.raw, app.raw, e) }
    }
}

impl Drop for ThirdPersonCamera {
    fn drop(&mut self) {
        unsafe { sys::mge_third_person_camera_destroy(self.raw) }
    }
}

/// A 2D camera in world units: position at the view centre, zoom = screen pixels per unit, y down.
pub struct Camera2D {
    raw: *mut sys::mge_camera2d,
}

impl Camera2D {
    pub fn new(viewport_width: f32, viewport_height: f32) -> Self {
        let raw = unsafe { sys::mge_camera2d_create(viewport_width, viewport_height) };
        assert!(!raw.is_null(), "mge_camera2d_create failed");
        Self { raw }
    }
    pub fn set_viewport(&mut self, width: f32, height: f32) {
        unsafe { sys::mge_camera2d_set_viewport(self.raw, width, height) }
    }
    pub fn set_position(&mut self, x: f32, y: f32) {
        unsafe { sys::mge_camera2d_set_position(self.raw, x, y) }
    }
    pub fn position(&self) -> (f32, f32) {
        let (mut x, mut y) = (0.0, 0.0);
        unsafe { sys::mge_camera2d_get_position(self.raw, &mut x, &mut y) };
        (x, y)
    }
    pub fn set_zoom(&mut self, zoom: f32) {
        unsafe { sys::mge_camera2d_set_zoom(self.raw, zoom) }
    }
    /// [`Camera2D::follow`] moves only when the target leaves the deadzone, then catches up (half-life seconds, 0 = snap).
    pub fn set_follow(
        &mut self,
        deadzone_half_width: f32,
        deadzone_half_height: f32,
        half_life: f32,
    ) {
        unsafe {
            sys::mge_camera2d_set_follow(
                self.raw,
                deadzone_half_width,
                deadzone_half_height,
                half_life,
            )
        }
    }
    /// Keeps the view inside these world bounds (`None` = unbounded).
    pub fn set_bounds(&mut self, bounds: Option<([f32; 2], [f32; 2])>) {
        let (on, (min, max)) = match bounds {
            Some(b) => (true, b),
            None => (false, ([0.0; 2], [0.0; 2])),
        };
        unsafe { sys::mge_camera2d_set_bounds(self.raw, on, min[0], min[1], max[0], max[1]) }
    }
    pub fn follow(&mut self, target_x: f32, target_y: f32, dt: f32) {
        unsafe { sys::mge_camera2d_follow(self.raw, target_x, target_y, dt) }
    }
    pub fn shake(&mut self, intensity: f32, duration: f32, seed: u32) {
        unsafe { sys::mge_camera2d_shake(self.raw, intensity, duration, seed) }
    }
    /// Advances the shake.
    pub fn update(&mut self, dt: f32) {
        unsafe { sys::mge_camera2d_update(self.raw, dt) }
    }
    pub fn world_to_screen(&self, x: f32, y: f32) -> (f32, f32) {
        let (mut sx, mut sy) = (0.0, 0.0);
        unsafe { sys::mge_camera2d_world_to_screen(self.raw, x, y, &mut sx, &mut sy) };
        (sx, sy)
    }
    pub fn screen_to_world(&self, x: f32, y: f32) -> (f32, f32) {
        let (mut wx, mut wy) = (0.0, 0.0);
        unsafe { sys::mge_camera2d_screen_to_world(self.raw, x, y, &mut wx, &mut wy) };
        (wx, wy)
    }
}

impl Drop for Camera2D {
    fn drop(&mut self) {
        unsafe { sys::mge_camera2d_destroy(self.raw) }
    }
}

/// Walk or fly for a [`CharacterController`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MoveMode {
    Walk = 0,
    Fly = 1,
}

/// A character controller component (movement settings; `grounded` is read back).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct CharacterController {
    pub mode: MoveMode,
    pub speed: f32,
    pub jump_speed: f32,
    pub gravity: f32,
    pub grounded: bool,
}

impl Default for CharacterController {
    fn default() -> Self {
        Self {
            mode: MoveMode::Walk,
            speed: 4.3,
            jump_speed: 8.0,
            gravity: 28.0,
            grounded: false,
        }
    }
}

/// A rigid body component.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RigidBody {
    pub velocity: [f32; 3],
    /// 0 = static
    pub mass: f32,
    pub restitution: f32,
    pub gravity_scale: f32,
    pub use_gravity: bool,
    pub kinematic: bool,
}

impl Default for RigidBody {
    fn default() -> Self {
        Self {
            velocity: [0.0; 3],
            mass: 1.0,
            restitution: 0.2,
            gravity_scale: 1.0,
            use_gravity: true,
            kinematic: false,
        }
    }
}

/// Easing curves (as the engine's tweens use them).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Ease {
    Linear = 0,
    InQuad,
    OutQuad,
    InOutQuad,
    InCubic,
    OutCubic,
    InOutCubic,
    InSine,
    OutSine,
    InOutSine,
    InExpo,
    OutExpo,
    InOutExpo,
    InBack,
    OutBack,
    InOutBack,
    InElastic,
    OutElastic,
    InBounce,
    OutBounce,
    InOutBounce,
}

impl Ease {
    /// The curve at `t` (clamped to [0, 1]).
    pub fn apply(self, t: f32) -> f32 {
        unsafe { sys::mge_ease_apply(self as _, t) }
    }
}

/// sfxr-style synthesis parameters for [`Sound::custom`].
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct SfxParams {
    /// 0 square, 1 saw, 2 sine, 3 noise, 4 triangle
    pub wave_type: i32,
    pub attack_time: f32,
    pub sustain_time: f32,
    pub sustain_punch: f32,
    pub decay_time: f32,
    pub start_frequency: f32,
    pub min_frequency: f32,
    pub slide: f32,
    pub delta_slide: f32,
    pub square_duty: f32,
    pub duty_sweep: f32,
    pub vibrato_depth: f32,
    pub vibrato_speed: f32,
    pub change_amount: f32,
    pub change_speed: f32,
    pub lp_filter_cutoff: f32,
    pub lp_filter_sweep: f32,
    pub lp_filter_resonance: f32,
    pub hp_filter_cutoff: f32,
    pub hp_filter_sweep: f32,
    pub phaser_offset: f32,
    pub phaser_sweep: f32,
    pub repeat_speed: f32,
}

impl Sound {
    /// Synthesizes a sound from sfxr-style parameters.
    pub fn custom(app: &mut App, p: &SfxParams) -> Option<Sound> {
        let raw_params = sys::mge_sfx_params {
            wave_type: p.wave_type,
            attack_time: p.attack_time,
            sustain_time: p.sustain_time,
            sustain_punch: p.sustain_punch,
            decay_time: p.decay_time,
            start_frequency: p.start_frequency,
            min_frequency: p.min_frequency,
            slide: p.slide,
            delta_slide: p.delta_slide,
            square_duty: p.square_duty,
            duty_sweep: p.duty_sweep,
            vibrato_depth: p.vibrato_depth,
            vibrato_speed: p.vibrato_speed,
            change_amount: p.change_amount,
            change_speed: p.change_speed,
            lp_filter_cutoff: p.lp_filter_cutoff,
            lp_filter_sweep: p.lp_filter_sweep,
            lp_filter_resonance: p.lp_filter_resonance,
            hp_filter_cutoff: p.hp_filter_cutoff,
            hp_filter_sweep: p.hp_filter_sweep,
            phaser_offset: p.phaser_offset,
            phaser_sweep: p.phaser_sweep,
            repeat_speed: p.repeat_speed,
        };
        let raw = unsafe { sys::mge_audio_sfx_create_custom(app.raw, &raw_params) };
        (!raw.is_null()).then_some(Sound { raw })
    }
    /// A WAV file relative to the asset root (or absolute).
    pub fn load_wav(app: &mut App, path: &str) -> Option<Sound> {
        let p = cstring(path);
        let raw = unsafe { sys::mge_audio_sample_load_wav(app.raw, p.as_ptr()) };
        (!raw.is_null()).then_some(Sound { raw })
    }
    /// Root mean square level of the samples (0 = silence).
    pub fn rms(&self) -> f32 {
        unsafe { sys::mge_audio_sample_rms(self.raw) }
    }
}

/// Voxel block id (0 = air).
pub type BlockId = u16;

/// A voxel block type.
#[derive(Debug, Clone, PartialEq)]
pub struct BlockDesc {
    pub name: String,
    pub solid: bool,
    pub opaque: bool,
    pub color: [f32; 4],
}

/// Block types for a [`VoxelWorld`]; headless.
pub struct BlockRegistry {
    raw: *mut sys::mge_block_registry,
}

impl Default for BlockRegistry {
    fn default() -> Self {
        Self::new()
    }
}

impl BlockRegistry {
    pub fn new() -> Self {
        Self {
            raw: unsafe { sys::mge_block_registry_create(std::ptr::null_mut()) },
        }
    }
    /// Returns the new block's id (1, 2, …).
    pub fn register(&mut self, desc: &BlockDesc) -> BlockId {
        let name = cstring(&desc.name);
        let raw = sys::mge_block_desc {
            name: name.as_ptr(),
            is_solid: desc.solid,
            is_opaque: desc.opaque,
            color: desc.color,
        };
        unsafe { sys::mge_block_register(self.raw, &raw) }
    }
}

impl Drop for BlockRegistry {
    fn drop(&mut self) {
        unsafe { sys::mge_block_registry_destroy(self.raw) }
    }
}

/// What [`VoxelWorld::raycast`] hit.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VoxelHit {
    pub block: [i32; 3],
    /// Face normal (e.g. [0, 1, 0] for the top)
    pub normal: [i32; 3],
    pub distance: f32,
    pub block_id: BlockId,
    pub point: [f32; 3],
}

type VoxelGenerator = Box<dyn Fn(i32, i32, i32) -> BlockId>;

/// A chunked voxel world generated on demand; borrows its [`BlockRegistry`] for `'r`.
pub struct VoxelWorld<'r> {
    raw: *mut sys::mge_voxel_world,
    _generator: Option<Box<VoxelGenerator>>,
    _registry: PhantomData<&'r BlockRegistry>,
}

unsafe extern "C" fn voxel_generator_trampoline(
    x: i32,
    y: i32,
    z: i32,
    user_data: *mut std::os::raw::c_void,
) -> sys::mge_block_id {
    // SAFETY: user_data is the Box<VoxelGenerator> the world owns for its whole life
    let generator = unsafe { &*(user_data as *const VoxelGenerator) };
    catch_unwind(AssertUnwindSafe(|| generator(x, y, z))).unwrap_or(0)
}

impl<'r> VoxelWorld<'r> {
    /// `generator(x, y, z)` returns the block at each position (stateless; called when chunks load). `None` = empty.
    pub fn new(
        registry: &'r BlockRegistry,
        generator: Option<impl Fn(i32, i32, i32) -> BlockId + 'static>,
    ) -> Self {
        let boxed: Option<Box<VoxelGenerator>> =
            generator.map(|g| Box::new(Box::new(g) as VoxelGenerator));
        let (callback, user_data) = match &boxed {
            Some(b) => (
                Some(voxel_generator_trampoline as unsafe extern "C" fn(_, _, _, _) -> _),
                &**b as *const VoxelGenerator as *mut std::os::raw::c_void,
            ),
            None => (None, std::ptr::null_mut()),
        };
        let raw = unsafe {
            sys::mge_voxel_world_create(std::ptr::null_mut(), registry.raw, callback, user_data)
        };
        Self {
            raw,
            _generator: boxed,
            _registry: PhantomData,
        }
    }
    pub fn block(&mut self, x: i32, y: i32, z: i32) -> BlockId {
        unsafe { sys::mge_voxel_world_get_block(self.raw, x, y, z) }
    }
    pub fn set_block(&mut self, x: i32, y: i32, z: i32, block: BlockId) -> bool {
        unsafe { sys::mge_voxel_world_set_block(self.raw, x, y, z, block) }
    }
    pub fn raycast(&mut self, origin: [f32; 3], dir: [f32; 3], max_dist: f32) -> Option<VoxelHit> {
        let mut hit: sys::mge_voxel_raycast_hit = unsafe { std::mem::zeroed() };
        let found = unsafe {
            sys::mge_voxel_world_raycast(
                self.raw,
                origin.as_ptr(),
                dir.as_ptr(),
                max_dist,
                &mut hit,
            )
        };
        found.then_some(VoxelHit {
            block: hit.block,
            normal: hit.normal,
            distance: hit.distance,
            block_id: hit.block_id,
            point: hit.point,
        })
    }
}

impl Drop for VoxelWorld<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_voxel_world_destroy(self.raw) }
    }
}

/// Navmesh query settings; `Default` = the engine defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct NavQueryOptions {
    /// Start/end farther than this from the mesh → no path
    pub max_snap_distance: f32,
    /// A* gives up after this many triangles
    pub max_expanded: i32,
    /// Drop corners that can be skipped in a straight line
    pub shortcut: bool,
}

impl Default for NavQueryOptions {
    fn default() -> Self {
        let mut r: sys::mge_nav_query_options = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_nav_query_options_default(&mut r) };
        Self {
            max_snap_distance: r.max_snap_distance,
            max_expanded: r.max_expanded,
            shortcut: r.shortcut,
        }
    }
}

impl NavQueryOptions {
    fn to_raw(self) -> sys::mge_nav_query_options {
        sys::mge_nav_query_options {
            struct_size: std::mem::size_of::<sys::mge_nav_query_options>(),
            max_snap_distance: self.max_snap_distance,
            max_expanded: self.max_expanded,
            shortcut: self.shortcut,
        }
    }
}

/// Grid path / flow field settings; `Default` = the engine defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct GridPathOptions {
    pub allow_diagonal: bool,
    /// Diagonals need one free orthogonal neighbour instead of two
    pub cut_corners: bool,
    pub max_expanded: i32,
    /// `grid_find_path`: free cells all cost 1, whatever their cost. Much faster around large obstacles (Jump
    /// Point Search)
    pub uniform_cost: bool,
}

impl Default for GridPathOptions {
    fn default() -> Self {
        let mut r: sys::mge_grid_path_options = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_grid_path_options_default(&mut r) };
        Self {
            allow_diagonal: r.allow_diagonal,
            cut_corners: r.cut_corners,
            max_expanded: r.max_expanded,
            uniform_cost: r.uniform_cost,
        }
    }
}

impl GridPathOptions {
    fn to_raw(self) -> sys::mge_grid_path_options {
        sys::mge_grid_path_options {
            struct_size: std::mem::size_of::<sys::mge_grid_path_options>(),
            allow_diagonal: self.allow_diagonal,
            cut_corners: self.cut_corners,
            max_expanded: self.max_expanded,
            uniform_cost: self.uniform_cost,
        }
    }
}

/// A navmesh path: points from start to end, and the off-mesh link taken to reach each (if any).
#[derive(Debug, Clone, PartialEq, Default)]
pub struct NavPath {
    pub points: Vec<[f32; 3]>,
    pub links: Vec<Option<i32>>,
}

impl NavPath {
    pub fn is_empty(&self) -> bool {
        self.points.is_empty()
    }
}

/// Where a navmesh raycast left the mesh.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct NavRaycastHit {
    /// Of start → end
    pub fraction: f32,
    pub position: [f32; 3],
}

/// A navigation mesh built from walkable triangles (Y up); headless.
pub struct NavMesh {
    pub(crate) raw: *mut sys::mge_navmesh,
}

impl NavMesh {
    /// Triangles steeper than `max_slope_degrees` (<= 0 → 45) are not walkable. Counter-clockwise front faces.
    pub fn build(positions: &[[f32; 3]], indices: &[u32], max_slope_degrees: f32) -> Option<Self> {
        let raw = unsafe {
            sys::mge_navmesh_build(
                positions.as_ptr().cast(),
                positions.len(),
                indices.as_ptr(),
                indices.len(),
                max_slope_degrees,
            )
        };
        (!raw.is_null()).then_some(Self { raw })
    }
    pub fn triangle_count(&self) -> i32 {
        unsafe { sys::mge_navmesh_triangle_count(self.raw) }
    }
    /// Connected walkable areas.
    pub fn region_count(&self) -> i32 {
        unsafe { sys::mge_navmesh_region_count(self.raw) }
    }
    /// Off-mesh link (jump, ladder, teleport); `cost` None = straight-line distance. Returns its index, or None
    /// when an end is farther than `max_snap_distance` from the mesh.
    pub fn add_link(
        &mut self,
        start: [f32; 3],
        end: [f32; 3],
        bidirectional: bool,
        cost: Option<f32>,
        user_id: u32,
        max_snap_distance: f32,
    ) -> Option<i32> {
        let i = unsafe {
            sys::mge_navmesh_add_link(
                self.raw,
                start.as_ptr(),
                end.as_ptr(),
                bidirectional,
                cost.unwrap_or(-1.0),
                user_id,
                max_snap_distance,
            )
        };
        (i >= 0).then_some(i)
    }
    /// Path start → end (empty when there is none).
    pub fn find_path(
        &self,
        start: [f32; 3],
        end: [f32; 3],
        options: &NavQueryOptions,
    ) -> Result<NavPath> {
        let raw_options = options.to_raw();
        let mut capacity = 64usize;
        loop {
            let mut points = vec![[0.0f32; 3]; capacity];
            let mut links = vec![-1i32; capacity];
            let n = unsafe {
                sys::mge_navmesh_find_path(
                    self.raw,
                    start.as_ptr(),
                    end.as_ptr(),
                    &raw_options,
                    points.as_mut_ptr().cast(),
                    links.as_mut_ptr(),
                    capacity,
                )
            };
            if n < 0 {
                return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
            }
            let n = n as usize;
            if n <= capacity {
                points.truncate(n);
                links.truncate(n);
                return Ok(NavPath {
                    points,
                    links: links.into_iter().map(|l| (l >= 0).then_some(l)).collect(),
                });
            }
            capacity = n;
        }
    }
    /// Straight line over the surface: where it leaves the mesh (wall or drop) before `end`, or None when clear.
    pub fn raycast(
        &self,
        start: [f32; 3],
        end: [f32; 3],
        max_snap_distance: f32,
    ) -> Option<NavRaycastHit> {
        let mut fraction = 0.0;
        let mut position = [0.0f32; 3];
        let blocked = unsafe {
            sys::mge_navmesh_raycast(
                self.raw,
                start.as_ptr(),
                end.as_ptr(),
                max_snap_distance,
                &mut fraction,
                position.as_mut_ptr(),
            )
        };
        blocked.then_some(NavRaycastHit { fraction, position })
    }
    /// Closest walkable point within `max_distance`.
    pub fn find_nearest(&self, point: [f32; 3], max_distance: f32) -> Option<[f32; 3]> {
        let mut out = [0.0f32; 3];
        let found = unsafe {
            sys::mge_navmesh_find_nearest(self.raw, point.as_ptr(), max_distance, out.as_mut_ptr())
        };
        found.then_some(out)
    }
}

impl Drop for NavMesh {
    fn drop(&mut self) {
        unsafe { sys::mge_navmesh_destroy(self.raw) }
    }
}

fn check_grid(width: i32, height: i32, costs: &[f32]) -> Result<()> {
    if width <= 0 || height <= 0 || costs.len() != width as usize * height as usize {
        return Err(Error {
            code: sys::MGE_ERROR_INVALID_ARGUMENT,
            message: "costs must hold width * height values".into(),
        });
    }
    Ok(())
}

/// A* on a grid of costs (row-major `costs[y * width + x]`; <= 0 blocked, else the cost of entering the cell).
/// Returns the cells from start to goal, both included (empty when there is no path).
pub fn grid_find_path(
    width: i32,
    height: i32,
    costs: &[f32],
    start: (i32, i32),
    goal: (i32, i32),
    options: &GridPathOptions,
) -> Result<Vec<(i32, i32)>> {
    check_grid(width, height, costs)?;
    let raw_options = options.to_raw();
    let mut capacity = 256usize;
    loop {
        let mut cells = vec![0i32; capacity * 2];
        let n = unsafe {
            sys::mge_grid_find_path(
                width,
                height,
                costs.as_ptr(),
                start.0,
                start.1,
                goal.0,
                goal.1,
                &raw_options,
                cells.as_mut_ptr(),
                capacity,
            )
        };
        if n < 0 {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        let n = n as usize;
        if n <= capacity {
            return Ok(cells[..n * 2].chunks(2).map(|c| (c[0], c[1])).collect());
        }
        capacity = n;
    }
}

/// A flow field towards the nearest goal on a cost grid (same rules as [`grid_find_path`]); headless.
pub struct FlowField {
    raw: *mut sys::mge_flow_field,
}

impl FlowField {
    pub fn build(
        width: i32,
        height: i32,
        costs: &[f32],
        goals: &[(i32, i32)],
        options: &GridPathOptions,
    ) -> Result<Self> {
        check_grid(width, height, costs)?;
        let flat: Vec<i32> = goals.iter().flat_map(|g| [g.0, g.1]).collect();
        let raw_options = options.to_raw();
        let raw = unsafe {
            sys::mge_flow_field_build(
                width,
                height,
                costs.as_ptr(),
                flat.as_ptr(),
                goals.len(),
                &raw_options,
            )
        };
        if raw.is_null() {
            Err(last_error(sys::MGE_ERROR))
        } else {
            Ok(Self { raw })
        }
    }
    /// Path cost to the nearest goal; infinite when blocked, outside or cut off.
    pub fn distance(&self, x: i32, y: i32) -> f32 {
        unsafe { sys::mge_flow_field_distance(self.raw, x, y) }
    }
    /// The next cell towards the goal; None at a goal or when unreachable.
    pub fn next(&self, x: i32, y: i32) -> Option<(i32, i32)> {
        let (mut nx, mut ny) = (0, 0);
        let ok = unsafe { sys::mge_flow_field_next(self.raw, x, y, &mut nx, &mut ny) };
        ok.then_some((nx, ny))
    }
    /// Unit direction towards the goal at a cell; (0, 0) when unreachable.
    pub fn direction(&self, x: i32, y: i32) -> (f32, f32) {
        let (mut dx, mut dy) = (0.0, 0.0);
        unsafe { sys::mge_flow_field_direction(self.raw, x, y, &mut dx, &mut dy) };
        (dx, dy)
    }
    /// Smooth direction at a position in cell units (cell (x, y) spans [x, x + 1) × [y, y + 1)).
    pub fn sample(&self, x: f32, y: f32) -> (f32, f32) {
        let (mut dx, mut dy) = (0.0, 0.0);
        unsafe { sys::mge_flow_field_sample(self.raw, x, y, &mut dx, &mut dy) };
        (dx, dy)
    }
}

impl Drop for FlowField {
    fn drop(&mut self) {
        unsafe { sys::mge_flow_field_destroy(self.raw) }
    }
}

/// A running tween ([`App::tween`]).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct TweenId(pub u32);

/// An event subscription ([`App::subscribe`]).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Subscription(pub u64);

/// A value animated from `from` to `to`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Tween {
    pub from: f32,
    pub to: f32,
    /// Seconds of one play
    pub duration: f32,
    pub delay: f32,
    pub ease: Ease,
    /// 1 = once, -1 = forever
    pub plays: i32,
    /// Every other play runs backwards
    pub yoyo: bool,
    /// Keeps running with a time scale of 0 (menus)
    pub unscaled: bool,
}

impl Tween {
    pub fn new(from: f32, to: f32, duration: f32) -> Self {
        Self {
            from,
            to,
            duration,
            delay: 0.0,
            ease: Ease::Linear,
            plays: 1,
            yoyo: false,
            unscaled: false,
        }
    }
}

/// Closures handed to the C API by key (tweens, events), owned on the main thread until they end or the app
/// shuts down. A closure runs outside any borrow, so it may start tweens or emit events itself.
pub(crate) mod callbacks {
    use std::cell::{Cell, RefCell};
    use std::collections::HashMap;
    use std::panic::{catch_unwind, AssertUnwindSafe};
    use std::rc::Rc;

    type EventHandler = Box<dyn FnMut(u32, &[u8])>;
    type AbilityHandler = Box<dyn FnMut(&super::abilities::AbilityEvent)>;
    type QuestHandler = Box<dyn FnMut(&super::quests::QuestEvent)>;
    type ItemHandler = Box<dyn FnMut(&super::items::ItemEvent)>;
    type AttributeHandler = Box<dyn FnMut(super::Entity, &str, f32, f32)>;

    type SystemFn = Box<dyn FnMut(&mut super::App, f32)>;

    pub enum Callback {
        System(SystemFn),
        Value(Box<dyn FnMut(f32)>),
        Unit(Box<dyn FnMut()>),
        Event(EventHandler),
        Ability(AbilityHandler),
        Item(ItemHandler),
        Quest(QuestHandler),
        Attribute(AttributeHandler),
    }

    #[derive(Default)]
    struct Store {
        next: u32,
        callbacks: HashMap<u32, Rc<RefCell<Callback>>>,
        tweens: HashMap<u32, (u32, Option<u32>)>,
        subscriptions: HashMap<u64, u32>,
    }

    thread_local! {
        static STORE: RefCell<Store> = RefCell::new(Store::default());
        static PANICKED: Cell<bool> = const { Cell::new(false) };
    }

    pub fn insert(callback: Callback) -> u32 {
        STORE.with(|s| {
            let mut s = s.borrow_mut();
            s.next += 1;
            let key = s.next;
            s.callbacks.insert(key, Rc::new(RefCell::new(callback)));
            key
        })
    }
    pub fn remove(key: u32) {
        STORE.with(|s| s.borrow_mut().callbacks.remove(&key));
    }
    pub fn track_tween(id: u32, update: u32, complete: Option<u32>) {
        STORE.with(|s| s.borrow_mut().tweens.insert(id, (update, complete)));
    }
    pub fn untrack_tween(id: u32) {
        let keys = STORE.with(|s| s.borrow_mut().tweens.remove(&id));
        if let Some((update, complete)) = keys {
            remove(update);
            if let Some(c) = complete {
                remove(c);
            }
        }
    }
    pub fn track_subscription(sub: u64, key: u32) {
        STORE.with(|s| s.borrow_mut().subscriptions.insert(sub, key));
    }
    pub fn untrack_subscription(sub: u64) {
        let key = STORE.with(|s| s.borrow_mut().subscriptions.remove(&sub));
        if let Some(k) = key {
            remove(k);
        }
    }
    pub(crate) fn mark_panicked() {
        PANICKED.with(|p| p.set(true));
    }
    /// Drops every closure; returns whether one panicked.
    pub fn reset() -> bool {
        STORE.with(|s| *s.borrow_mut() = Store::default());
        PANICKED.with(|p| p.replace(false))
    }

    /// Two 32-bit keys in one user_data pointer (0 = none).
    pub fn pack(update: u32, complete: Option<u32>) -> *mut std::ffi::c_void {
        (((complete.unwrap_or(0) as u64) << 32) | update as u64) as usize as *mut std::ffi::c_void
    }
    fn unpack(user: *mut std::ffi::c_void) -> (u32, u32) {
        let v = user as usize as u64;
        (v as u32, (v >> 32) as u32)
    }

    fn call(key: u32, f: impl FnOnce(&mut Callback)) {
        let callback = STORE.with(|s| s.borrow().callbacks.get(&key).cloned());
        let Some(callback) = callback else { return };
        // A closure that re-enters itself (publish inside its own handler) is skipped rather than aliased
        let Ok(mut callback) = callback.try_borrow_mut() else {
            return;
        };
        if catch_unwind(AssertUnwindSafe(|| f(&mut callback))).is_err() {
            PANICKED.with(|p| p.set(true));
        }
    }

    pub unsafe extern "C" fn system(
        app: *mut super::sys::mge_app,
        dt: f32,
        user: *mut std::ffi::c_void,
    ) {
        let mut app = super::App {
            raw: app,
            _main_thread: std::marker::PhantomData,
        };
        call(user as usize as u32, |c| {
            if let Callback::System(f) = c {
                f(&mut app, dt)
            }
        });
    }
    pub unsafe extern "C" fn tween_update(value: f32, user: *mut std::ffi::c_void) {
        call(unpack(user).0, |c| {
            if let Callback::Value(f) = c {
                f(value)
            }
        });
    }
    pub unsafe extern "C" fn tween_complete(user: *mut std::ffi::c_void) {
        let (update, complete) = unpack(user);
        if complete != 0 {
            call(complete, |c| {
                if let Callback::Unit(f) = c {
                    f()
                }
            });
        }
        // The tween is over: release its closures
        let id = STORE.with(|s| {
            s.borrow()
                .tweens
                .iter()
                .find(|(_, keys)| keys.0 == update)
                .map(|(id, _)| *id)
        });
        match id {
            Some(id) => untrack_tween(id),
            None => remove(update),
        }
    }
    pub unsafe extern "C" fn event(
        event_type: u32,
        payload: *const std::ffi::c_void,
        size: usize,
        user: *mut std::ffi::c_void,
    ) {
        let bytes: &[u8] = if payload.is_null() || size == 0 {
            &[]
        } else {
            // SAFETY: the C API passes a payload of `size` bytes valid during the call
            unsafe { std::slice::from_raw_parts(payload.cast(), size) }
        };
        call(user as usize as u32, |c| {
            if let Callback::Event(f) = c {
                f(event_type, bytes)
            }
        });
    }

    pub unsafe extern "C" fn ability(
        event: *const super::sys::mge_ability_event,
        user: *mut std::ffi::c_void,
    ) {
        // SAFETY: the C API passes an event valid during the call
        let event = super::abilities::event_from(unsafe { &*event });
        call(user as usize as u32, |c| {
            if let Callback::Ability(f) = c {
                f(&event)
            }
        });
    }

    pub unsafe extern "C" fn quest(
        event: *const super::sys::mge_quest_event,
        user: *mut std::ffi::c_void,
    ) {
        // SAFETY: the C API passes an event valid during the call
        let event = super::quests::event_from(unsafe { &*event });
        call(user as usize as u32, |c| {
            if let Callback::Quest(f) = c {
                f(&event)
            }
        });
    }

    pub unsafe extern "C" fn item(
        event: *const super::sys::mge_item_event,
        user: *mut std::ffi::c_void,
    ) {
        // SAFETY: the C API passes an event valid during the call
        let event = super::items::event_from(unsafe { &*event });
        call(user as usize as u32, |c| {
            if let Callback::Item(f) = c {
                f(&event)
            }
        });
    }

    pub unsafe extern "C" fn attribute(
        entity: super::sys::mge_entity,
        name: *const std::ffi::c_char,
        before: f32,
        after: f32,
        user: *mut std::ffi::c_void,
    ) {
        // SAFETY: the C API passes a string valid during the call
        let name = unsafe { std::ffi::CStr::from_ptr(name) }.to_string_lossy();
        call(user as usize as u32, |c| {
            if let Callback::Attribute(f) = c {
                f(super::Entity(entity), &name, before, after)
            }
        });
    }

    // Sequence steps are owned by their Sequence (see below); their user_data points into it.
    pub unsafe extern "C" fn sequence_call(user: *mut std::ffi::c_void) {
        // SAFETY: points to a Box<dyn FnMut()> owned by the live Sequence
        let f = unsafe { &mut *(user as *mut Box<dyn FnMut()>) };
        if catch_unwind(AssertUnwindSafe(f)).is_err() {
            PANICKED.with(|p| p.set(true));
        }
    }
    pub unsafe extern "C" fn sequence_during(t: f32, user: *mut std::ffi::c_void) {
        // SAFETY: as above
        let f = unsafe { &mut *(user as *mut Box<dyn FnMut(f32)>) };
        if catch_unwind(AssertUnwindSafe(|| f(t))).is_err() {
            PANICKED.with(|p| p.set(true));
        }
    }
    pub unsafe extern "C" fn sequence_until(user: *mut std::ffi::c_void) -> bool {
        // SAFETY: as above
        let f = unsafe { &mut *(user as *mut Box<dyn FnMut() -> bool>) };
        catch_unwind(AssertUnwindSafe(f)).unwrap_or_else(|_| {
            PANICKED.with(|p| p.set(true));
            true
        })
    }
}

#[allow(dead_code)] // Held only to keep the closures alive
enum SequenceStep {
    Call(Box<Box<dyn FnMut()>>),
    During(Box<Box<dyn FnMut(f32)>>),
    Until(Box<Box<dyn FnMut() -> bool>>),
}

/// Steps run one after another on the app clock once played; owns its closures. Inert after the app shuts down.
pub struct Sequence {
    raw: *mut sys::mge_sequence,
    /// Keeps the closures (and the addresses handed to C) alive
    _steps: Vec<SequenceStep>,
}

impl Sequence {
    pub fn new(app: &mut App) -> Self {
        Self {
            raw: unsafe { sys::mge_sequence_create(app.raw) },
            _steps: Vec::new(),
        }
    }
    pub fn wait(&mut self, seconds: f32) -> &mut Self {
        unsafe { sys::mge_sequence_wait(self.raw, seconds) };
        self
    }
    pub fn call(&mut self, f: impl FnMut() + 'static) -> &mut Self {
        let mut boxed: Box<Box<dyn FnMut()>> = Box::new(Box::new(f));
        let user = &mut *boxed as *mut Box<dyn FnMut()> as *mut std::ffi::c_void;
        unsafe { sys::mge_sequence_call(self.raw, Some(callbacks::sequence_call), user) };
        self._steps.push(SequenceStep::Call(boxed));
        self
    }
    /// `f(t)` every frame for `seconds`, t from 0 to 1 (exactly 1 on the last call).
    pub fn during(&mut self, seconds: f32, f: impl FnMut(f32) + 'static) -> &mut Self {
        let mut boxed: Box<Box<dyn FnMut(f32)>> = Box::new(Box::new(f));
        let user = &mut *boxed as *mut Box<dyn FnMut(f32)> as *mut std::ffi::c_void;
        unsafe {
            sys::mge_sequence_during(self.raw, seconds, Some(callbacks::sequence_during), user)
        };
        self._steps.push(SequenceStep::During(boxed));
        self
    }
    /// Waits until `condition()` returns true.
    pub fn wait_until(&mut self, condition: impl FnMut() -> bool + 'static) -> &mut Self {
        let mut boxed: Box<Box<dyn FnMut() -> bool>> = Box::new(Box::new(condition));
        let user = &mut *boxed as *mut Box<dyn FnMut() -> bool> as *mut std::ffi::c_void;
        unsafe { sys::mge_sequence_wait_until(self.raw, Some(callbacks::sequence_until), user) };
        self._steps.push(SequenceStep::Until(boxed));
        self
    }
    pub fn set_loop(&mut self, looping: bool) -> &mut Self {
        unsafe { sys::mge_sequence_set_loop(self.raw, looping) };
        self
    }
    /// Starts (or restarts) from the first step.
    pub fn play(&mut self) {
        unsafe { sys::mge_sequence_play(self.raw) }
    }
    pub fn stop(&mut self) {
        unsafe { sys::mge_sequence_stop(self.raw) }
    }
    pub fn finished(&self) -> bool {
        unsafe { sys::mge_sequence_finished(self.raw) }
    }
}

impl Drop for Sequence {
    fn drop(&mut self) {
        // Destroy first: the C sequence must stop calling the closures before they are freed
        unsafe { sys::mge_sequence_destroy(self.raw) }
    }
}

/// Field types for [`App::add_component_field`]. `Entity` fields are remapped when a scene loads.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum FieldType {
    Bool = 0,
    I32,
    U32,
    I64,
    F32,
    F64,
    /// [f32; 2]
    Vec2,
    /// [f32; 3]
    Vec3,
    /// [f32; 4]
    Vec4,
    /// [f32; 4]: x, y, z, w
    Quat,
    Entity,
}

/// When a system runs: every fixed step, every frame before rendering, or while rendering.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum SystemPhase {
    Fixed = 0,
    Update = 1,
    Render = 2,
}
