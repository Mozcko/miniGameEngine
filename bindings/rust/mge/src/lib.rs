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

pub mod math;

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
    if runner.panicked {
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
        if unsafe { sys::mge_input_last_device(self.raw) } as i32
            == sys::MGE_INPUT_DEVICE_GAMEPAD as i32
        {
            InputDevice::Gamepad
        } else {
            InputDevice::KeyboardMouse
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
