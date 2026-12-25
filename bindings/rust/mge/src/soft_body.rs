//! Ropes and cloths (#512): grids of particles in world space, one row for a rope, that a
//! [`PhysicsWorld`](crate::physics::PhysicsWorld) moves in its step. They collide with voxels, rigid bodies and
//! characters but don't push them. Particle (column, row) is `row * columns + column`.

use crate::{check, sys, App, Entity, Mesh, Result};

/// What it is made of; `Default` = the engine's defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SoftBodyDesc {
    /// Half the thickness
    pub radius: f32,
    /// kg, of the whole
    pub mass: f32,
    pub friction: f32,
    pub gravity_scale: f32,
    /// Speed that it loses, 1/s
    pub damping: f32,
    /// How much air slows it down and wind pushes it
    pub drag: f32,
    /// Rope: share that it gets longer per N. Cloth: per N on each metre
    pub stretch: f32,
    /// Cloth: how much its squares give into rhombs, m/N. More = softer folds
    pub shear: f32,
    /// Against bending. Rope: N·m² (1 = a hose), cloth: N·m (0.01 = canvas)
    pub stiffness: f32,
    pub can_sleep: bool,
}

impl SoftBodyDesc {
    fn raw(&self) -> sys::mge_soft_body_desc {
        sys::mge_soft_body_desc {
            struct_size: std::mem::size_of::<sys::mge_soft_body_desc>(),
            radius: self.radius,
            mass: self.mass,
            friction: self.friction,
            gravity_scale: self.gravity_scale,
            damping: self.damping,
            drag: self.drag,
            stretch: self.stretch,
            shear: self.shear,
            stiffness: self.stiffness,
            can_sleep: self.can_sleep,
        }
    }
}

impl Default for SoftBodyDesc {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut r: sys::mge_soft_body_desc = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_soft_body_desc_default(&mut r) };
        Self {
            radius: r.radius,
            mass: r.mass,
            friction: r.friction,
            gravity_scale: r.gravity_scale,
            damping: r.damping,
            drag: r.drag,
            stretch: r.stretch,
            shear: r.shear,
            stiffness: r.stiffness,
            can_sleep: r.can_sleep,
        }
    }
}

/// Adds or replaces the entity's soft body with a rope of 2 particles or more. `length` 0 = the distance between
/// the ends; if longer it hangs down. It needs pins to stay up. The entity needs no Transform.
pub fn set_rope(
    app: &mut App,
    entity: Entity,
    from: [f32; 3],
    to: [f32; 3],
    particles: i32,
    length: f32,
    desc: &SoftBodyDesc,
) -> Result<()> {
    check(unsafe {
        sys::mge_soft_body_set_rope(
            app.raw,
            entity.0,
            from.as_ptr(),
            to.as_ptr(),
            particles,
            length,
            &desc.raw(),
        )
    })
}

/// A rectangle, from its corner (0, 0).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Sheet {
    pub corner: [f32; 3],
    /// Along its columns
    pub right: [f32; 3],
    /// Along its rows
    pub down: [f32; 3],
    /// Particles, 2 or more
    pub columns: i32,
    pub rows: i32,
}

/// Adds or replaces the entity's soft body with a cloth.
pub fn set_cloth(app: &mut App, entity: Entity, sheet: &Sheet, desc: &SoftBodyDesc) -> Result<()> {
    check(unsafe {
        sys::mge_soft_body_set_cloth(
            app.raw,
            entity.0,
            sheet.corner.as_ptr(),
            sheet.right.as_ptr(),
            sheet.down.as_ptr(),
            sheet.columns,
            sheet.rows,
            &desc.raw(),
        )
    })
}

/// Changes the settings of the one that it has, and wakes it.
pub fn set_desc(app: &mut App, entity: Entity, desc: &SoftBodyDesc) -> Result<()> {
    check(unsafe { sys::mge_soft_body_set_desc(app.raw, entity.0, &desc.raw()) })
}

pub fn has_soft_body(app: &App, entity: Entity) -> bool {
    unsafe { sys::mge_soft_body_has(app.raw, entity.0) }
}

pub fn remove_soft_body(app: &mut App, entity: Entity) {
    unsafe { sys::mge_soft_body_remove(app.raw, entity.0) }
}

/// Holds a particle where it is now: to an entity with a Transform, that it follows, or to the world.
pub fn pin(app: &mut App, entity: Entity, particle: u32, to: Option<Entity>) -> Result<()> {
    let to = to.unwrap_or(Entity::NULL);
    check(unsafe { sys::mge_soft_body_pin(app.raw, entity.0, particle, to.0) })
}

pub fn unpin(app: &mut App, entity: Entity, particle: u32) -> Result<()> {
    check(unsafe { sys::mge_soft_body_unpin(app.raw, entity.0, particle) })
}

pub fn wake(app: &mut App, entity: Entity) -> Result<()> {
    check(unsafe { sys::mge_soft_body_wake(app.raw, entity.0) })
}

/// All of it at once, with its pins to the world: teleports.
pub fn shift(app: &mut App, entity: Entity, offset: [f32; 3]) -> Result<()> {
    check(unsafe { sys::mge_soft_body_shift(app.raw, entity.0, offset.as_ptr()) })
}

/// A soft body after the last step.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SoftBodyState {
    pub columns: usize,
    /// 1 = a rope
    pub rows: usize,
    pub pins: usize,
    pub sleeping: bool,
}

pub fn state(app: &App, entity: Entity) -> Option<SoftBodyState> {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_soft_body_state = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_soft_body_state>();
    let r = unsafe { sys::mge_soft_body_get_state(app.raw, entity.0, &mut raw) };
    (r == sys::MGE_OK).then_some(SoftBodyState {
        columns: raw.columns as usize,
        rows: raw.rows as usize,
        pins: raw.pins as usize,
        sleeping: raw.sleeping,
    })
}

/// Where its particles are; empty if it has no soft body.
pub fn positions(app: &App, entity: Entity) -> Vec<[f32; 3]> {
    let count = unsafe { sys::mge_soft_body_positions(app.raw, entity.0, std::ptr::null_mut(), 0) };
    let mut out = vec![[0.0; 3]; count as usize];
    unsafe { sys::mge_soft_body_positions(app.raw, entity.0, out.as_mut_ptr().cast(), count) };
    out
}

/// How a soft body looks; `Default` = the engine's defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SoftMeshOptions {
    /// Of a rope
    pub sides: i32,
    /// Of a rope: pieces drawn between two particles
    pub smoothing: i32,
    pub color: [f32; 4],
    /// Cloth: the whole of it is 0..uv_scale. Rope: around, and per metre
    pub uv_scale: [f32; 2],
}

impl Default for SoftMeshOptions {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut r: sys::mge_soft_mesh_options = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_soft_mesh_options_default(&mut r) };
        Self {
            sides: r.sides,
            smoothing: r.smoothing,
            color: r.color,
            uv_scale: r.uv_scale,
        }
    }
}

/// Makes of a mesh from [`Mesh::dynamic`] the shape of the soft body, in world space (draw it with an identity
/// matrix), between its last two steps: `alpha` = [`App::alpha`]. Once per frame.
pub fn update_mesh(
    app: &mut App,
    entity: Entity,
    mesh: &Mesh,
    alpha: f32,
    options: &SoftMeshOptions,
) -> Result<()> {
    let raw = sys::mge_soft_mesh_options {
        struct_size: std::mem::size_of::<sys::mge_soft_mesh_options>(),
        sides: options.sides,
        smoothing: options.smoothing,
        color: options.color,
        uv_scale: options.uv_scale,
    };
    check(unsafe { sys::mge_soft_body_update_mesh(app.raw, entity.0, mesh.raw, alpha, &raw) })
}
