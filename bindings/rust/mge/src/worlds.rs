//! Large worlds (#383): a floating origin (world = origin as f64 + local as f32) and cell streaming of scene
//! files around a focus point.

use crate::{sys, App};
use std::ffi::CString;
use std::marker::PhantomData;
use std::panic::{catch_unwind, AssertUnwindSafe};

/// Keeps positions near zero by rebasing the app's root Transforms when the focus drifts too far.
pub struct FloatingOrigin {
    raw: *mut sys::mge_floating_origin,
}

impl FloatingOrigin {
    /// Rebases when the focus is farther than `threshold` from the origin; the origin snaps to `granularity`.
    /// None for a threshold of 0 or less.
    pub fn new(threshold: f64, granularity: f64) -> Option<Self> {
        let raw = unsafe { sys::mge_floating_origin_create(threshold, granularity) };
        (!raw.is_null()).then_some(Self { raw })
    }
    /// Rebases (the app's root Transforms too, when given) once the focus passed the threshold; returns the
    /// shift applied, to subtract from your own local positions.
    pub fn update(&self, app: Option<&mut App>, focus: [f32; 3]) -> Option<[f32; 3]> {
        let mut shift = [0.0f32; 3];
        let raw_app = app.map_or(std::ptr::null_mut(), |a| a.raw);
        unsafe {
            sys::mge_floating_origin_update(self.raw, raw_app, focus.as_ptr(), shift.as_mut_ptr())
        }
        .then_some(shift)
    }
    pub fn origin(&self) -> [f64; 3] {
        let mut o = [0.0; 3];
        unsafe { sys::mge_floating_origin_get(self.raw, o.as_mut_ptr()) };
        o
    }
    pub fn to_world(&self, local: [f32; 3]) -> [f64; 3] {
        let mut w = [0.0; 3];
        unsafe { sys::mge_floating_origin_to_world(self.raw, local.as_ptr(), w.as_mut_ptr()) };
        w
    }
    pub fn to_local(&self, world: [f64; 3]) -> [f32; 3] {
        let mut l = [0.0; 3];
        unsafe { sys::mge_floating_origin_to_local(self.raw, world.as_ptr(), l.as_mut_ptr()) };
        l
    }
    pub fn rebase_count(&self) -> i32 {
        unsafe { sys::mge_floating_origin_rebase_count(self.raw) }
    }
}

impl Drop for FloatingOrigin {
    fn drop(&mut self) {
        unsafe { sys::mge_floating_origin_destroy(self.raw) }
    }
}

/// How the world is cut into cells.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct PartitionSettings {
    pub cell_size: f64,
    /// Cells nearer than this load…
    pub load_radius: f64,
    /// …and unload beyond this (>= load_radius)
    pub unload_radius: f64,
    /// false: cells on the xz grid; true: 3D cells
    pub vertical: bool,
    pub max_loads_per_update: i32,
}

fn default_settings() -> sys::mge_partition_settings {
    // SAFETY: a zeroed POD struct filled by the C API
    let mut raw: sys::mge_partition_settings = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_partition_settings>();
    unsafe { sys::mge_partition_settings_default(&mut raw) };
    raw
}

impl Default for PartitionSettings {
    fn default() -> Self {
        let raw = default_settings();
        Self {
            cell_size: raw.cell_size,
            load_radius: raw.load_radius,
            unload_radius: raw.unload_radius,
            vertical: raw.vertical,
            max_loads_per_update: raw.max_loads_per_update,
        }
    }
}

/// Returns a cell's mge-scene JSON (positions relative to the cell's minimum corner), or None when empty.
pub type CellLoader = Box<dyn FnMut(i32, i32, i32) -> Option<String>>;

struct LoaderState {
    loader: CellLoader,
    /// The last text handed to C (copied by the engine before the call returns)
    last: Option<CString>,
}

unsafe extern "C" fn load_trampoline(
    x: i32,
    y: i32,
    z: i32,
    user: *mut std::ffi::c_void,
) -> *const std::ffi::c_char {
    // SAFETY: user points to the LoaderState boxed in the live CellStreamer
    let state = unsafe { &mut *(user as *mut LoaderState) };
    let text = catch_unwind(AssertUnwindSafe(|| (state.loader)(x, y, z))).unwrap_or_else(|_| {
        crate::callbacks::mark_panicked();
        None
    });
    state.last = text.map(|t| crate::cstring(&t));
    state.last.as_ref().map_or(std::ptr::null(), |c| c.as_ptr())
}

/// Loads scene cells near a focus point through a loader (on the main thread) and destroys distant ones.
/// Inert once the app shuts down.
pub struct CellStreamer<'o> {
    raw: *mut sys::mge_cell_streamer,
    _loader: Box<LoaderState>,
    _origin: PhantomData<&'o FloatingOrigin>,
}

impl<'o> CellStreamer<'o> {
    pub fn new(
        app: &mut App,
        origin: &'o FloatingOrigin,
        settings: &PartitionSettings,
        loader: impl FnMut(i32, i32, i32) -> Option<String> + 'static,
    ) -> Option<Self> {
        let raw_settings = sys::mge_partition_settings {
            cell_size: settings.cell_size,
            load_radius: settings.load_radius,
            unload_radius: settings.unload_radius,
            vertical: settings.vertical,
            max_loads_per_update: settings.max_loads_per_update,
            ..default_settings()
        };
        let mut state = Box::new(LoaderState {
            loader: Box::new(loader),
            last: None,
        });
        let user = &mut *state as *mut LoaderState as *mut std::ffi::c_void;
        let raw = unsafe {
            sys::mge_cell_streamer_create(
                app.raw,
                origin.raw,
                &raw_settings,
                Some(load_trampoline),
                user,
            )
        };
        (!raw.is_null()).then_some(Self {
            raw,
            _loader: state,
            _origin: PhantomData,
        })
    }
    /// focus: local position. Unloads distant cells and asks for up to `max_loads_per_update` new ones,
    /// which appear in the world on the next update.
    pub fn update(&self, focus: [f32; 3]) {
        unsafe { sys::mge_cell_streamer_update(self.raw, focus.as_ptr()) }
    }
    /// Loads and instantiates every cell wanted around focus now (loading screens, teleports).
    pub fn flush(&self, focus: [f32; 3]) {
        unsafe { sys::mge_cell_streamer_flush(self.raw, focus.as_ptr()) }
    }
    pub fn resident_count(&self) -> u32 {
        unsafe { sys::mge_cell_streamer_resident_count(self.raw) }
    }
    pub fn entity_count(&self) -> u32 {
        unsafe { sys::mge_cell_streamer_entity_count(self.raw) }
    }
    /// Entities of a resident cell; None when it isn't resident.
    pub fn cell_entities(&self, x: i32, y: i32, z: i32) -> Option<u32> {
        let n = unsafe { sys::mge_cell_streamer_cell_entities(self.raw, x, y, z) };
        (n >= 0).then_some(n as u32)
    }
}

impl Drop for CellStreamer<'_> {
    fn drop(&mut self) {
        // Destroy first: the engine must stop calling the loader before it is freed
        unsafe { sys::mge_cell_streamer_destroy(self.raw) }
    }
}
