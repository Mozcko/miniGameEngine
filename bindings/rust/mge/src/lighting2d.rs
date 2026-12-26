//! Sprites and 2D lights (#529): point and spot lights, shadows and normal maps for what is drawn in 2D.

use crate::{check, sys, App, Camera2D, Result, Texture};

/// For [`App::sprite`].
#[derive(Debug, Clone, Copy)]
pub struct Sprite<'a> {
    /// Of the pivot, in logical pixels
    pub position: [f32; 2],
    /// Below 0: mirrored
    pub size: [f32; 2],
    /// In the sprite, 0..1: its middle by default
    pub pivot: [f32; 2],
    /// Radians, clockwise
    pub rotation: f32,
    /// The part of the texture; v goes up: 0, 0 is its bottom left
    pub uv_min: [f32; 2],
    pub uv_max: [f32; 2],
    pub tint: [f32; 4],
    pub flip_x: bool,
    pub flip_y: bool,
    /// Pixel art
    pub nearest: bool,
    /// For lights: x to the right of the texture, y to its top
    pub normal_map: Option<&'a Texture>,
}

impl Default for Sprite<'_> {
    fn default() -> Self {
        let mut raw: sys::mge_sprite = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_sprite_default(&mut raw) };
        Self {
            position: raw.position,
            size: raw.size,
            pivot: raw.pivot,
            rotation: raw.rotation,
            uv_min: raw.uv_min,
            uv_max: raw.uv_max,
            tint: raw.tint,
            flip_x: raw.flip_x,
            flip_y: raw.flip_y,
            nearest: raw.nearest,
            normal_map: None,
        }
    }
}

/// A point light, or a spot with `outer_angle` below 180. In world units: usually pixels.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Light2D {
    pub color: [f32; 3],
    pub intensity: f32,
    /// There it ends
    pub range: f32,
    /// Over the picture. Lower: normal maps are seen more. 0: they don't count
    pub height: f32,
    /// Spots: degrees from the direction with all the light
    pub inner_angle: f32,
    /// Where the light of spots ends. 180: a point light
    pub outer_angle: f32,
    /// Of the edges of its shadows
    pub softness: f32,
    pub casts_shadow: bool,
}

impl Default for Light2D {
    fn default() -> Self {
        let mut raw: sys::mge_light2d = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_light2d_default(&mut raw) };
        Self {
            color: raw.color,
            intensity: raw.intensity,
            range: raw.range,
            height: raw.height,
            inner_angle: raw.inner_angle,
            outer_angle: raw.outer_angle,
            softness: raw.softness,
            casts_shadow: raw.casts_shadow,
        }
    }
}

/// Lights and what stops them, with y down as in [`Camera2D`]. Each frame: [`clear`](Self::clear), add what is
/// there, and [`App::set_lighting_2d`].
#[derive(Debug)]
pub struct Lighting2D {
    raw: *mut sys::mge_lighting2d,
}

impl Default for Lighting2D {
    fn default() -> Self {
        Self::new()
    }
}

impl Lighting2D {
    pub fn new() -> Self {
        let raw = unsafe { sys::mge_lighting2d_create() };
        assert!(!raw.is_null(), "mge_lighting2d_create failed");
        Self { raw }
    }
    /// Everywhere, also in shadows.
    pub fn set_ambient(&mut self, ambient: [f32; 3]) {
        unsafe { sys::mge_lighting2d_set_ambient(self.raw, ambient.as_ptr()) };
    }
    /// How deep light gets into what stops it.
    pub fn set_depth(&mut self, depth: f32) -> Result<()> {
        check(unsafe { sys::mge_lighting2d_set_depth(self.raw, depth) })
    }
    /// Without lights and shapes.
    pub fn clear(&mut self) {
        unsafe { sys::mge_lighting2d_clear(self.raw) }
    }
    /// `direction`: of spots, in radians; 0 is to the right, and more is clockwise.
    pub fn add_light(&mut self, light: &Light2D, x: f32, y: f32, direction: f32) {
        let raw = sys::mge_light2d {
            struct_size: std::mem::size_of::<sys::mge_light2d>(),
            color: light.color,
            intensity: light.intensity,
            range: light.range,
            height: light.height,
            inner_angle: light.inner_angle,
            outer_angle: light.outer_angle,
            softness: light.softness,
            casts_shadow: light.casts_shadow,
        };
        unsafe { sys::mge_lighting2d_add_light(self.raw, &raw, x, y, direction) };
    }
    /// A shape that light doesn't go through: its corners, or those of a line if it isn't closed.
    pub fn add_occluder(&mut self, points: &[[f32; 2]], closed: bool) -> Result<()> {
        check(unsafe {
            sys::mge_lighting2d_add_occluder(
                self.raw,
                points.as_ptr().cast(),
                points.len() as i32,
                closed,
            )
        })
    }
    /// Rows of `width` tiles from the top; those that are true stop light. The first one starts at `origin`.
    pub fn add_tiles(
        &mut self,
        solid: &[bool],
        width: usize,
        tile_size: [f32; 2],
        origin: [f32; 2],
    ) -> Result<()> {
        let height = solid.len().checked_div(width).unwrap_or(0);
        check(unsafe {
            sys::mge_lighting2d_add_tiles(
                self.raw,
                solid.as_ptr().cast(),
                width as i32,
                height as i32,
                tile_size.as_ptr(),
                origin.as_ptr(),
            )
        })
    }
    /// For [`light_at`](Self::light_at) without drawing. [`App::set_lighting_2d`] does it too, for what is on
    /// screen.
    pub fn build(&mut self, min: [f32; 2], max: [f32; 2]) {
        unsafe { sys::mge_lighting2d_build(self.raw, min.as_ptr(), max.as_ptr()) };
    }
    /// The light there, as built, for a surface that faces the camera: is the player in the dark?
    pub fn light_at(&self, x: f32, y: f32) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_lighting2d_light_at(self.raw, x, y, out.as_mut_ptr()) };
        out
    }
}

impl Drop for Lighting2D {
    fn drop(&mut self) {
        unsafe { sys::mge_lighting2d_destroy(self.raw) }
    }
}

impl Texture {
    /// The normal map of a picture (RGBA) whose bright parts stand out, `strength` pixels from black to white.
    pub fn normal_map(
        app: &mut App,
        width: i32,
        height: i32,
        pixels: &[u8],
        strength: f32,
    ) -> Option<Texture> {
        if width <= 0 || height <= 0 || pixels.len() != width as usize * height as usize * 4 {
            return None;
        }
        let raw = unsafe {
            sys::mge_texture_create_normal_map(app.raw, width, height, pixels.as_ptr(), strength)
        };
        (!raw.is_null()).then_some(Texture { raw })
    }
}

impl App {
    /// In `on_render`, like [`App::image`].
    pub fn sprite(&mut self, texture: &Texture, sprite: &Sprite) {
        let raw = sys::mge_sprite {
            struct_size: std::mem::size_of::<sys::mge_sprite>(),
            position: sprite.position,
            size: sprite.size,
            pivot: sprite.pivot,
            rotation: sprite.rotation,
            uv_min: sprite.uv_min,
            uv_max: sprite.uv_max,
            tint: sprite.tint,
            flip_x: sprite.flip_x,
            flip_y: sprite.flip_y,
            nearest: sprite.nearest,
            normal_map: sprite.normal_map.map_or(std::ptr::null_mut(), |t| t.raw),
        };
        unsafe { sys::mge_ui_sprite(self.raw, texture.raw, &raw) };
    }
    /// In `on_render`, for what is drawn in 2D in this frame. `camera`: the one it is drawn through; `None`: the
    /// world is the logical pixels of the window.
    pub fn set_lighting_2d(&mut self, lighting: &mut Lighting2D, camera: Option<&Camera2D>) {
        let camera = camera.map_or(std::ptr::null(), |c| c.raw.cast_const());
        unsafe { sys::mge_ui_set_lighting2d(self.raw, lighting.raw, camera) };
    }
    /// `false`: what is drawn in 2D from here on isn't lit, like a HUD. Each frame begins with `true`.
    pub fn set_lit(&mut self, lit: bool) {
        unsafe { sys::mge_ui_set_lit(self.raw, lit) }
    }
}
