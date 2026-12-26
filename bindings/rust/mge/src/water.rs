//! Water, reflection probes and reflections of what is in view (#526).

use crate::{check, sys, App, Entity, Mesh, Result};

/// A surface of water, for [`App::draw_water`]: waves that move, what is under it bent and dimmed with the
/// depth, foam where it is shallow, and reflections.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Water {
    /// From the calm level to the highest crest, in metres. 0: calm
    pub wave_height: f32,
    /// Of the longest waves, from crest to crest
    pub wave_length: f32,
    /// Times that of real waves of these lengths
    pub wave_speed: f32,
    /// Where they go to, in x and z
    pub wave_direction: [f32; 2],
    /// 0: all of them the same way; 1: up to 60 degrees to the sides
    pub wave_spread: f32,
    /// Light that deep water gives back
    pub color: [f32; 3],
    /// Of the light of what is under it, lost per metre. 0: like glass
    pub absorption: [f32; 3],
    /// How much the waves bend what is under it. 0: not at all
    pub refraction: f32,
    /// Strength of the small waves that only the light shows
    pub ripples: f32,
    /// Of the largest of them, in metres
    pub ripple_size: f32,
    /// Small for a small sharp sun
    pub roughness: f32,
    /// How much is mirrored
    pub reflection: f32,
    /// Also what else is in view
    pub screen_reflections: bool,
    pub foam_color: [f32; 3],
    /// Where the water is less deep than this, in metres. 0: none
    pub foam: f32,
}

impl Default for Water {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call; the same below
        let mut raw: sys::mge_water = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_water_default(&mut raw) };
        Self {
            wave_height: raw.wave_height,
            wave_length: raw.wave_length,
            wave_speed: raw.wave_speed,
            wave_direction: raw.wave_direction,
            wave_spread: raw.wave_spread,
            color: raw.color,
            absorption: raw.absorption,
            refraction: raw.refraction,
            ripples: raw.ripples,
            ripple_size: raw.ripple_size,
            roughness: raw.roughness,
            reflection: raw.reflection,
            screen_reflections: raw.screen_reflections,
            foam_color: raw.foam_color,
            foam: raw.foam,
        }
    }
}

impl Water {
    fn to_raw(self) -> sys::mge_water {
        sys::mge_water {
            struct_size: std::mem::size_of::<sys::mge_water>(),
            wave_height: self.wave_height,
            wave_length: self.wave_length,
            wave_speed: self.wave_speed,
            wave_direction: self.wave_direction,
            wave_spread: self.wave_spread,
            color: self.color,
            absorption: self.absorption,
            refraction: self.refraction,
            ripples: self.ripples,
            ripple_size: self.ripple_size,
            roughness: self.roughness,
            reflection: self.reflection,
            screen_reflections: self.screen_reflections,
            foam_color: self.foam_color,
            foam: self.foam,
        }
    }
    /// Above the calm level at x, z in the world: for what floats on it or dives. The time is that of
    /// [`App::draw_water`].
    pub fn height_at(&self, x: f32, z: f32, time: f64) -> f32 {
        unsafe { sys::mge_water_height_at(&self.to_raw(), x, z, time) }
    }
    pub fn normal_at(&self, x: f32, z: f32, time: f64) -> [f32; 3] {
        let mut normal = [0.0; 3];
        unsafe { sys::mge_water_normal_at(&self.to_raw(), x, z, time, normal.as_mut_ptr()) };
        normal
    }
}

/// A component: what the place looks like from here, in all directions, for the glTF models, terrain with
/// `pbr` and water in its box. The picture is taken by itself, and again when the entity moves or `revision`
/// changes. Give a room a box that ends at the walls; smaller probes cover larger ones.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ReflectionProbe {
    /// The box is around the entity's Transform
    pub size: [f32; 3],
    /// From the middle of the box to where the picture is taken
    pub offset: [f32; 3],
    /// Outside of the box it fades over this many metres
    pub blend: f32,
    pub intensity: f32,
    /// 0 to 1: how much it also replaces the ambient light
    pub diffuse: f32,
    /// False: as if everything were far away, such as outside
    pub box_projection: bool,
    pub enabled: bool,
    /// Of [`App::set_draw_layers`]: what is in the picture. Leave out what moves
    pub layers: u32,
    pub revision: u32,
}

impl Default for ReflectionProbe {
    fn default() -> Self {
        let mut raw: sys::mge_reflection_probe = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_reflection_probe_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

impl ReflectionProbe {
    pub fn new(size: [f32; 3]) -> Self {
        Self {
            size,
            ..Self::default()
        }
    }
    fn from_raw(raw: &sys::mge_reflection_probe) -> Self {
        Self {
            size: raw.size,
            offset: raw.offset,
            blend: raw.blend,
            intensity: raw.intensity,
            diffuse: raw.diffuse,
            box_projection: raw.box_projection,
            enabled: raw.enabled,
            layers: raw.layers,
            revision: raw.revision,
        }
    }
}

/// Reflections of what the camera sees ([`App::set_screen_reflections`]). They show the frame before, and
/// only what is in it: a probe or the sky fills in the rest.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ScreenReflections {
    /// How far away a surface sees something, in metres
    pub max_distance: f32,
    /// Rougher surfaces don't have them
    pub max_roughness: f32,
    /// How far behind something a ray still hits it, in metres
    pub thickness: f32,
    /// 1: they replace the other reflections
    pub intensity: f32,
    /// Along each ray, up to 256
    pub steps: i32,
}

impl Default for ScreenReflections {
    fn default() -> Self {
        let mut raw: sys::mge_screen_reflections = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_screen_reflections_default(&mut raw) };
        Self {
            max_distance: raw.max_distance,
            max_roughness: raw.max_roughness,
            thickness: raw.thickness,
            intensity: raw.intensity,
            steps: raw.steps,
        }
    }
}

impl App {
    /// In `on_render`, like [`App::draw_mesh`], but after everything opaque. The mesh is flat, with vertices
    /// every metre or so if the waves should be seen ([`Mesh::grid`]). Time: in seconds, such as
    /// [`App::elapsed`]. What is under it is bent and dimmed only with [`App::set_post`], also with every
    /// effect off.
    pub fn draw_water(&mut self, mesh: &Mesh, model: &[f32; 16], water: &Water, time: f64) {
        let raw = water.to_raw();
        unsafe { sys::mge_renderer_draw_water(self.raw, mesh.raw, model.as_ptr(), &raw, time) };
    }
    pub fn set_reflection_probe(&mut self, entity: Entity, probe: &ReflectionProbe) -> Result<()> {
        let raw = sys::mge_reflection_probe {
            size: probe.size,
            offset: probe.offset,
            blend: probe.blend,
            intensity: probe.intensity,
            diffuse: probe.diffuse,
            box_projection: probe.box_projection,
            enabled: probe.enabled,
            layers: probe.layers,
            revision: probe.revision,
        };
        check(unsafe { sys::mge_reflection_probe_set(self.raw, entity.0, &raw) })
    }
    pub fn reflection_probe(&self, entity: Entity) -> Option<ReflectionProbe> {
        let mut raw: sys::mge_reflection_probe = unsafe { std::mem::zeroed() };
        let found = unsafe { sys::mge_reflection_probe_get(self.raw, entity.0, &mut raw) };
        (found == sys::MGE_OK).then(|| ReflectionProbe::from_raw(&raw))
    }
    pub fn has_reflection_probe(&self, entity: Entity) -> bool {
        unsafe { sys::mge_reflection_probe_has(self.raw, entity.0) }
    }
    pub fn remove_reflection_probe(&mut self, entity: Entity) {
        unsafe { sys::mge_reflection_probe_remove(self.raw, entity.0) }
    }
    /// Takes the pictures of all probes again, after the light or the scene changed.
    pub fn refresh_probes(&mut self) {
        unsafe { sys::mge_renderer_refresh_probes(self.raw) }
    }
    /// Reflections of what the camera sees, on smooth glTF models and terrain with `pbr`. `None`: off, as at
    /// first. They need [`App::set_post`], also with every effect off.
    pub fn set_screen_reflections(&mut self, settings: Option<&ScreenReflections>) -> Result<()> {
        let Some(s) = settings else {
            return check(unsafe {
                sys::mge_renderer_set_screen_reflections(self.raw, std::ptr::null())
            });
        };
        let raw = sys::mge_screen_reflections {
            struct_size: std::mem::size_of::<sys::mge_screen_reflections>(),
            enabled: true,
            max_distance: s.max_distance,
            max_roughness: s.max_roughness,
            thickness: s.thickness,
            intensity: s.intensity,
            steps: s.steps,
        };
        check(unsafe { sys::mge_renderer_set_screen_reflections(self.raw, &raw) })
    }
}
