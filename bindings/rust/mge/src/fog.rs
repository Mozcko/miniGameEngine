//! Volumetric fog (#527): the sun, through its shadows, and the local lights are seen in it as shafts and halos.

use crate::{check, sys, App, Result};

/// For [`App::set_volumetric_fog`]. On everything that is drawn in 3D. The fog of [`crate::Lighting`] is a colour
/// that grows with distance; both can be on.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VolumetricFog {
    /// Of the light that is lost in each metre
    pub density: f32,
    /// Of the light that it sends on; darker: smoke
    pub color: [f32; 3],
    /// 0: to all sides; towards 1: on ahead, a glow around the sun
    pub anisotropy: f32,
    /// How much of the sun is seen in it
    pub sun: f32,
    /// How much of the local lights is seen in it
    pub local_lights: f32,
    /// How much of the ambient light is seen in it
    pub ambient: f32,
    /// Up to there it is this dense, in metres
    pub base_height: f32,
    /// Above, times exp(-falloff * metres). 0: the same everywhere
    pub height_falloff: f32,
    /// In metres. What is farther away gets the fog up to there
    pub distance: f32,
    /// Banks of fog. 0: even; 1: with holes
    pub noise: f32,
    /// In metres
    pub noise_size: f32,
    /// Moves the banks, in metres per second
    pub wind: [f32; 3],
    /// Across, up and into the picture
    pub cells: [u32; 3],
    /// In each cell, up to 16: more for thin shafts
    pub samples: u32,
}

impl Default for VolumetricFog {
    fn default() -> Self {
        let mut raw: sys::mge_volumetric_fog = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_volumetric_fog_default(&mut raw) };
        Self {
            density: raw.density,
            color: raw.color,
            anisotropy: raw.anisotropy,
            sun: raw.sun,
            local_lights: raw.local_lights,
            ambient: raw.ambient,
            base_height: raw.base_height,
            height_falloff: raw.height_falloff,
            distance: raw.distance,
            noise: raw.noise,
            noise_size: raw.noise_size,
            wind: raw.wind,
            cells: raw.cells,
            samples: raw.samples,
        }
    }
}

impl App {
    /// `None`: off, as it is at first.
    pub fn set_volumetric_fog(&mut self, settings: Option<&VolumetricFog>) -> Result<()> {
        let Some(s) = settings else {
            return check(unsafe {
                sys::mge_renderer_set_volumetric_fog(self.raw, std::ptr::null())
            });
        };
        let raw = sys::mge_volumetric_fog {
            struct_size: std::mem::size_of::<sys::mge_volumetric_fog>(),
            enabled: true,
            density: s.density,
            color: s.color,
            anisotropy: s.anisotropy,
            sun: s.sun,
            local_lights: s.local_lights,
            ambient: s.ambient,
            base_height: s.base_height,
            height_falloff: s.height_falloff,
            distance: s.distance,
            noise: s.noise,
            noise_size: s.noise_size,
            wind: s.wind,
            cells: s.cells,
            samples: s.samples,
        };
        check(unsafe { sys::mge_renderer_set_volumetric_fog(self.raw, &raw) })
    }
}
