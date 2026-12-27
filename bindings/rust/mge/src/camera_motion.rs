//! Ways through points, and cameras in the hands of somebody or after a blow (#547). They need no app.
//!
//! ```
//! # fn main() -> mge::Result<()> {
//! use mge::camera_motion::{shake, CameraNoise, Spline};
//! let rail = Spline::new(&[[0.0, 2.0, 0.0], [4.0, 2.0, -1.0], [8.0, 3.0, -6.0]], false)?;
//! let seconds = 1.5;
//! let mut position = rail.at(2.0 * seconds); // At 2 m/s
//! let mut rotation = [0.0, 0.0, 0.0, 1.0];
//! CameraNoise::handheld(1.0, 0).apply(seconds, &mut position, &mut rotation)?;
//! shake(1.0, seconds, 0.6, 0, &mut position, &mut rotation)?;
//! # Ok(()) }
//! ```

use crate::{check, last_error, sys, Result};

/// A smooth way through points, for cameras, trains or patrols, measured in metres: whatever goes along it has the speed
/// that it wants.
#[derive(Debug)]
pub struct Spline {
    raw: *mut sys::mge_spline,
}

impl Drop for Spline {
    fn drop(&mut self) {
        unsafe { sys::mge_spline_destroy(self.raw) }
    }
}

impl Spline {
    /// It needs two points or more. `closed`: back to the first one.
    pub fn new(points: &[[f32; 3]], closed: bool) -> Result<Self> {
        let raw =
            unsafe { sys::mge_spline_create(points.as_ptr().cast(), points.len() as i32, closed) };
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        Ok(Spline { raw })
    }
    pub fn length(&self) -> f32 {
        unsafe { sys::mge_spline_length(self.raw) }
    }
    /// `distance` from the start: beyond the ends, the ends; if it's closed, round and round.
    pub fn at(&self, distance: f32) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_spline_at(self.raw, distance, out.as_mut_ptr()) }
        out
    }
    /// Where it goes there, of length 1.
    pub fn direction(&self, distance: f32) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_spline_direction(self.raw, distance, out.as_mut_ptr()) }
        out
    }
    /// The distance of its place closest to a point.
    pub fn nearest(&self, point: [f32; 3]) -> f32 {
        unsafe { sys::mge_spline_nearest(self.raw, point.as_ptr()) }
    }
}

/// A camera in the hands of somebody. A function of the time: a replay gives the same picture.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct CameraNoise {
    /// As far as it turns, more or less.
    pub degrees: f32,
    /// As far as it moves.
    pub metres: f32,
    /// How often it goes from one side to the other.
    pub hertz: f32,
    /// Each one moves in its own way.
    pub seed: u32,
}

impl CameraNoise {
    /// 1: a calm person. 3: somebody who runs.
    pub fn handheld(strength: f32, seed: u32) -> Self {
        let mut raw = sys::mge_camera_noise {
            degrees: 0.0,
            metres: 0.0,
            hertz: 0.0,
            seed: 0,
        };
        unsafe { sys::mge_camera_noise_handheld(strength, seed, &mut raw) }
        CameraNoise {
            degrees: raw.degrees,
            metres: raw.metres,
            hertz: raw.hertz,
            seed: raw.seed,
        }
    }
    /// Moves a camera, given by its position and its rotation x, y, z, w, before it is drawn: don't keep the result for the
    /// next frame.
    pub fn apply(
        &self,
        seconds: f32,
        position: &mut [f32; 3],
        rotation: &mut [f32; 4],
    ) -> Result<()> {
        let raw = sys::mge_camera_noise {
            degrees: self.degrees,
            metres: self.metres,
            hertz: self.hertz,
            seed: self.seed,
        };
        check(unsafe {
            sys::mge_camera_noise_apply(&raw, seconds, position.as_mut_ptr(), rotation.as_mut_ptr())
        })
    }
}

/// Moves a camera after a blow. `strength` 1: an explosion near by. `seconds`: since it; it's over after `duration` (0.6 or
/// so).
pub fn shake(
    strength: f32,
    seconds: f32,
    duration: f32,
    seed: u32,
    position: &mut [f32; 3],
    rotation: &mut [f32; 4],
) -> Result<()> {
    check(unsafe {
        sys::mge_camera_shake_apply(
            strength,
            seconds,
            duration,
            seed,
            position.as_mut_ptr(),
            rotation.as_mut_ptr(),
        )
    })
}
