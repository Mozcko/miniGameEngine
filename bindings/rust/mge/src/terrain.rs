//! Terrain (#525): ground as a grid of heights, x to the right and z towards the camera, drawn with less detail in
//! the distance. Rigid bodies and capsules stand on it, and all of them follow the edits. Everything but the
//! drawing works in headless apps too.

use crate::{check, cstring, sys, App, Entity, Result, Texture};

/// Of [`Rule`], [`Terrain::paint`] and [`Terrain::set_layer`]: 0 to 7.
pub const LAYERS: i32 = sys::MGE_TERRAIN_LAYERS as i32;

/// Hills for [`Terrain::add_noise`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Noise {
    pub seed: u32,
    /// From -height to height; ridged from 0 to height
    pub height: f32,
    /// Of the largest hills
    pub size: f32,
    /// Each one adds hills of half the size and half the height
    pub octaves: i32,
    /// How far, in metres, everything is pushed around, for less regular shapes
    pub bend: f32,
    /// Sharp ranges of mountains
    pub ridged: bool,
    /// Ridged: 1 = a tent, more = steeper towards the top
    pub sharpness: f32,
}

impl Default for Noise {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call; the same below
        let mut raw: sys::mge_terrain_noise = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_terrain_noise_default(&mut raw) };
        Self {
            seed: raw.seed,
            height: raw.height,
            size: raw.size,
            octaves: raw.octaves,
            bend: raw.bend,
            ridged: raw.ridged,
            sharpness: raw.sharpness,
        }
    }
}

/// Where a layer grows by itself. Heights in the world, slopes in degrees (0 is flat).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Rule {
    pub layer: i32,
    pub min_height: f32,
    pub max_height: f32,
    /// It fades in over this height
    pub height_blend: f32,
    pub min_slope: f32,
    pub max_slope: f32,
    pub slope_blend: f32,
    pub strength: f32,
    /// 0 to 1: patches where it doesn't grow, or less
    pub noise: f32,
    pub noise_size: f32,
    pub seed: u32,
}

impl Rule {
    /// Everywhere.
    pub fn new(layer: i32) -> Self {
        let mut raw: sys::mge_terrain_rule = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_terrain_rule_default(&mut raw) };
        Self {
            layer,
            min_height: raw.min_height,
            max_height: raw.max_height,
            height_blend: raw.height_blend,
            min_slope: raw.min_slope,
            max_slope: raw.max_slope,
            slope_blend: raw.slope_blend,
            strength: raw.strength,
            noise: raw.noise,
            noise_size: raw.noise_size,
            seed: raw.seed,
        }
    }
}

/// What a layer looks like. The textures are copied.
#[derive(Clone, Copy)]
pub struct Layer<'a> {
    pub albedo: Option<&'a Texture>,
    pub normal: Option<&'a Texture>,
    /// g: roughness, b: metallic; times those below
    pub metallic_roughness: Option<&'a Texture>,
    pub color: [f32; 3],
    /// In the world, for one copy of the picture
    pub tile_size: f32,
    /// With [`Settings::pbr`]
    pub roughness: f32,
    pub metallic: f32,
    pub normal_scale: f32,
    /// Also seen from the sides, for cliffs
    pub triplanar: bool,
}

impl Default for Layer<'_> {
    fn default() -> Self {
        let mut raw: sys::mge_terrain_layer = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_terrain_layer_default(&mut raw) };
        Self {
            albedo: None,
            normal: None,
            metallic_roughness: None,
            color: raw.color,
            tile_size: raw.tile_size,
            roughness: raw.roughness,
            metallic: raw.metallic,
            normal_scale: raw.normal_scale,
            triplanar: raw.triplanar,
        }
    }
}

/// How all of it is drawn.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Settings {
    /// Up to how many samples from the camera all are drawn: 96 or more
    pub detail: f32,
    /// Of a layer. Only before the first layer and the first drawing
    pub texture_size: u32,
    pub pbr: bool,
    pub receives_decals: bool,
    /// 0 to 1: brighter and darker patches, so that one doesn't see the pictures repeat
    pub variation: f32,
    pub variation_size: f32,
}

impl Default for Settings {
    fn default() -> Self {
        let mut raw: sys::mge_terrain_settings = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_terrain_settings_default(&mut raw) };
        Self {
            detail: raw.detail,
            texture_size: raw.texture_size,
            pbr: raw.pbr,
            receives_decals: raw.receives_decals,
            variation: raw.variation,
            variation_size: raw.variation_size,
        }
    }
}

/// Where a capsule is after [`Terrain::move_capsule`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Move {
    pub feet: [f32; 3],
    pub ground_normal: [f32; 3],
    pub grounded: bool,
    /// Steeper than it can climb
    pub on_steep_slope: bool,
    pub hit_wall: bool,
}

/// The ground that a ray meets.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Hit {
    pub point: [f32; 3],
    pub normal: [f32; 3],
}

pub struct Terrain {
    raw: *mut sys::mge_terrain,
}

impl Terrain {
    fn wrap(raw: *mut sys::mge_terrain) -> Result<Self> {
        if raw.is_null() {
            return Err(crate::last_error(sys::MGE_ERROR_INVALID_ARGUMENT as i32));
        }
        Ok(Self { raw })
    }
    /// Flat. `samples` along x and z, 2 or more: 2049 x 2049 with a spacing of 1 are 4 km². `origin`: where the first
    /// one is. Without an app it can't be drawn.
    pub fn new(
        app: Option<&mut App>,
        samples: (i32, i32),
        spacing: f32,
        origin: [f32; 3],
    ) -> Result<Self> {
        let app = app.map_or(std::ptr::null_mut(), |a| a.raw);
        Self::wrap(unsafe {
            sys::mge_terrain_create(app, samples.0, samples.1, spacing, origin.as_ptr())
        })
    }
    /// From the brightness of a PNG, its top row at the lowest z: black is `heights.0`, white `heights.1`.
    pub fn from_png(
        app: Option<&mut App>,
        path: &str,
        heights: (f32, f32),
        spacing: f32,
        origin: [f32; 3],
    ) -> Result<Self> {
        let app = app.map_or(std::ptr::null_mut(), |a| a.raw);
        let path = cstring(path);
        Self::wrap(unsafe {
            sys::mge_terrain_create_from_png(
                app,
                path.as_ptr(),
                heights.0,
                heights.1,
                spacing,
                origin.as_ptr(),
            )
        })
    }
    /// Samples along x and z.
    pub fn size(&self) -> (i32, i32) {
        let (mut x, mut z) = (0, 0);
        unsafe { sys::mge_terrain_get_size(self.raw, &mut x, &mut z) };
        (x, z)
    }
    /// With everything on it but the bodies made of it: move their Transform.
    pub fn set_origin(&mut self, origin: [f32; 3]) {
        unsafe { sys::mge_terrain_set_origin(self.raw, origin.as_ptr()) }
    }

    /// Over the origin, row after row.
    pub fn heights(&self) -> Vec<f32> {
        let (x, z) = self.size();
        let mut all = vec![0.0; x as usize * z as usize];
        unsafe { sys::mge_terrain_get_heights(self.raw, all.as_mut_ptr(), all.len()) };
        all
    }
    pub fn set_heights(&mut self, heights: &[f32]) -> Result<()> {
        check(unsafe { sys::mge_terrain_set_heights(self.raw, heights.as_ptr(), heights.len()) })
    }
    /// Adds hills to the heights that there are, so several can be combined.
    pub fn add_noise(&mut self, noise: &Noise) -> Result<()> {
        let raw = sys::mge_terrain_noise {
            struct_size: std::mem::size_of::<sys::mge_terrain_noise>(),
            seed: noise.seed,
            height: noise.height,
            size: noise.size,
            octaves: noise.octaves,
            bend: noise.bend,
            ridged: noise.ridged,
            sharpness: noise.sharpness,
        };
        check(unsafe { sys::mge_terrain_add_noise(self.raw, &raw) })
    }
    /// A round brush, strongest in the middle; a negative amount digs. After an edit,
    /// [wake](crate::physics::wake) the bodies that lie there.
    pub fn raise(&mut self, x: f32, z: f32, radius: f32, amount: f32) {
        unsafe { sys::mge_terrain_raise(self.raw, x, z, radius, amount) }
    }
    /// Towards a height in the world; strength 1: all the way.
    pub fn flatten(&mut self, x: f32, z: f32, radius: f32, height: f32, strength: f32) {
        unsafe { sys::mge_terrain_flatten(self.raw, x, z, radius, height, strength) }
    }
    pub fn smooth(&mut self, x: f32, z: f32, radius: f32, strength: f32) {
        if radius > 0.0 {
            unsafe { sys::mge_terrain_smooth(self.raw, x, z, radius, strength) }
        }
    }
    pub fn smooth_all(&mut self, times: u32) {
        unsafe { sys::mge_terrain_smooth(self.raw, 0.0, 0.0, 0.0, times as f32) }
    }

    /// In the world; beyond the border as at the border.
    pub fn height_at(&self, x: f32, z: f32) -> f32 {
        unsafe { sys::mge_terrain_height_at(self.raw, x, z) }
    }
    pub fn normal_at(&self, x: f32, z: f32) -> [f32; 3] {
        let mut normal = [0.0; 3];
        unsafe { sys::mge_terrain_normal_at(self.raw, x, z, normal.as_mut_ptr()) };
        normal
    }
    pub fn raycast(&self, origin: [f32; 3], direction: [f32; 3], max_distance: f32) -> Option<Hit> {
        let mut hit = Hit {
            point: [0.0; 3],
            normal: [0.0; 3],
        };
        unsafe {
            sys::mge_terrain_raycast(
                self.raw,
                origin.as_ptr(),
                direction.as_ptr(),
                max_distance,
                hit.point.as_mut_ptr(),
                hit.normal.as_mut_ptr(),
            )
        }
        .then_some(hit)
    }

    /// The layer takes the place of the others, most in the middle. At first, layer 0 is everywhere.
    pub fn paint(&mut self, x: f32, z: f32, radius: f32, layer: i32, strength: f32) {
        unsafe { sys::mge_terrain_paint(self.raw, x, z, radius, layer, strength) }
    }
    /// Each rule covers what is there with its layer, one after the other.
    pub fn apply_rules(&mut self, rules: &[Rule]) -> Result<()> {
        let raw: Vec<_> = rules
            .iter()
            .map(|r| sys::mge_terrain_rule {
                struct_size: std::mem::size_of::<sys::mge_terrain_rule>(),
                layer: r.layer,
                min_height: r.min_height,
                max_height: r.max_height,
                height_blend: r.height_blend,
                min_slope: r.min_slope,
                max_slope: r.max_slope,
                slope_blend: r.slope_blend,
                strength: r.strength,
                noise: r.noise,
                noise_size: r.noise_size,
                seed: r.seed,
            })
            .collect();
        check(unsafe { sys::mge_terrain_apply_rules(self.raw, raw.as_ptr(), raw.len() as i32) })
    }
    /// The one with the most weight, e.g. for the sound of steps.
    pub fn layer_at(&self, x: f32, z: f32) -> i32 {
        unsafe { sys::mge_terrain_layer_at(self.raw, x, z) }
    }
    pub fn set_layer(&mut self, index: i32, layer: &Layer) -> Result<()> {
        let texture = |t: Option<&Texture>| t.map_or(std::ptr::null(), |t| t.raw as *const _);
        let raw = sys::mge_terrain_layer {
            struct_size: std::mem::size_of::<sys::mge_terrain_layer>(),
            albedo: texture(layer.albedo),
            normal: texture(layer.normal),
            metallic_roughness: texture(layer.metallic_roughness),
            color: layer.color,
            tile_size: layer.tile_size,
            roughness: layer.roughness,
            metallic: layer.metallic,
            normal_scale: layer.normal_scale,
            triplanar: layer.triplanar,
        };
        check(unsafe { sys::mge_terrain_set_layer(self.raw, index, &raw) })
    }
    pub fn set_settings(&mut self, settings: &Settings) -> Result<()> {
        let raw = sys::mge_terrain_settings {
            struct_size: std::mem::size_of::<sys::mge_terrain_settings>(),
            detail: settings.detail,
            texture_size: settings.texture_size,
            pbr: settings.pbr,
            receives_decals: settings.receives_decals,
            variation: settings.variation,
            variation_size: settings.variation_size,
        };
        check(unsafe { sys::mge_terrain_set_settings(self.raw, &raw) })
    }
    /// In [`Game::render`](crate::Game::render), like [`App::draw_mesh`].
    pub fn draw(&self, app: &mut App) {
        unsafe { sys::mge_renderer_draw_terrain(app.raw, self.raw) }
    }

    /// The entity's rigid body becomes the ground, for [`PhysicsWorld::step`](crate::physics::PhysicsWorld::step). It
    /// needs a Transform, at 0, 0, 0 unless the ground should lie elsewhere.
    pub fn set_body(&self, app: &mut App, entity: Entity) -> Result<()> {
        check(unsafe { sys::mge_rigid_body_set_terrain(app.raw, entity.0, self.raw) })
    }
    /// Moves an upright capsule, such as a character, by `delta`: along the ground, up to slopes of `max_slope`
    /// degrees. `was_grounded`: after the last step, so that it stays on the ground downhill. Gravity is part of
    /// `delta`. `size`: radius and height.
    pub fn move_capsule(
        &self,
        feet: [f32; 3],
        size: (f32, f32),
        delta: [f32; 3],
        max_slope: f32,
        was_grounded: bool,
    ) -> Result<Move> {
        let mut m: sys::mge_terrain_move = unsafe { std::mem::zeroed() };
        check(unsafe {
            sys::mge_terrain_move_capsule(
                self.raw,
                feet.as_ptr(),
                size.0,
                size.1,
                delta.as_ptr(),
                max_slope,
                was_grounded,
                &mut m,
            )
        })?;
        Ok(Move {
            feet: m.feet,
            ground_normal: m.ground_normal,
            grounded: m.grounded,
            on_steep_slope: m.on_steep_slope,
            hit_wall: m.hit_wall,
        })
    }
}

impl Drop for Terrain {
    fn drop(&mut self) {
        unsafe { sys::mge_terrain_destroy(self.raw) }
    }
}
