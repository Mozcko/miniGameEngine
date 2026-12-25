//! Rigid bodies on the engine's own solver (#507): boxes, spheres, capsules and static triangle meshes that
//! rotate, against each other and voxel worlds. Always present, headless and deterministic.

use crate::{check, sys, App, Entity, Result, VoxelWorld};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Shape {
    Box = 0,
    Sphere = 1,
    /// Along local y
    Capsule = 2,
    /// Static triangles, whatever the mass
    Mesh = 3,
}

/// Triangles for bodies with [`Shape::Mesh`], in the space of their body. A body keeps them after this is
/// dropped.
pub struct CollisionMesh {
    raw: *mut sys::mge_collision_mesh,
}

impl CollisionMesh {
    /// 3 indices per triangle; None if no triangle is usable.
    pub fn new(positions: &[[f32; 3]], indices: &[u32]) -> Option<Self> {
        let raw = unsafe {
            sys::mge_collision_mesh_create(
                positions.as_ptr().cast(),
                positions.len(),
                indices.as_ptr(),
                indices.len(),
            )
        };
        (!raw.is_null()).then_some(Self { raw })
    }
}

impl Drop for CollisionMesh {
    fn drop(&mut self) {
        unsafe { sys::mge_collision_mesh_destroy(self.raw) }
    }
}

/// A rigid body; start from [`BodyDesc::new`] or one of the shapes.
#[derive(Clone, Copy)]
pub struct BodyDesc<'a> {
    pub shape: Shape,
    /// Box
    pub half_extents: [f32; 3],
    /// Sphere, capsule
    pub radius: f32,
    /// Capsule: total, with both caps
    pub height: f32,
    /// Always None in what [`body`] returns
    pub mesh: Option<&'a CollisionMesh>,
    /// kg; 0 = static, or with a velocity a moving platform that nothing stops
    pub mass: f32,
    pub friction: f32,
    pub restitution: f32,
    pub gravity_scale: f32,
    pub linear_damping: f32,
    pub angular_damping: f32,
    /// false: only moves, and a box stays aligned with the axes (cheaper)
    pub rotates: bool,
    pub velocity: [f32; 3],
    /// rad/s around the world's axes
    pub angular_velocity: [f32; 3],
    /// Only read: resting on something after the last step
    pub grounded: bool,
    /// At rest, it costs nothing until something disturbs it (bodies that rotate)
    pub can_sleep: bool,
    /// Only read
    pub sleeping: bool,
}

fn raw_default(shape: Shape) -> sys::mge_rigid_body_desc {
    // SAFETY: a zeroed POD struct filled by the C API, which also sets struct_size
    let mut raw: sys::mge_rigid_body_desc = unsafe { std::mem::zeroed() };
    unsafe { sys::mge_rigid_body_desc_default(&mut raw, shape as _) };
    raw
}

impl<'a> BodyDesc<'a> {
    /// The engine's defaults: 1 kg that rotates.
    pub fn new(shape: Shape) -> Self {
        Self::from_raw(&raw_default(shape))
    }
    pub fn cuboid(half_extents: [f32; 3], mass: f32) -> Self {
        Self {
            half_extents,
            mass,
            ..Self::new(Shape::Box)
        }
    }
    pub fn sphere(radius: f32, mass: f32) -> Self {
        Self {
            radius,
            mass,
            ..Self::new(Shape::Sphere)
        }
    }
    pub fn capsule(radius: f32, height: f32, mass: f32) -> Self {
        Self {
            radius,
            height,
            mass,
            ..Self::new(Shape::Capsule)
        }
    }
    /// Level geometry: it never moves.
    pub fn static_mesh(mesh: &'a CollisionMesh) -> Self {
        Self {
            mesh: Some(mesh),
            ..Self::new(Shape::Mesh)
        }
    }

    fn from_raw(r: &sys::mge_rigid_body_desc) -> Self {
        Self {
            shape: match r.shape {
                sys::MGE_BODY_SPHERE => Shape::Sphere,
                sys::MGE_BODY_CAPSULE => Shape::Capsule,
                sys::MGE_BODY_MESH => Shape::Mesh,
                _ => Shape::Box,
            },
            half_extents: r.half_extents,
            radius: r.radius,
            height: r.height,
            mesh: None,
            mass: r.mass,
            friction: r.friction,
            restitution: r.restitution,
            gravity_scale: r.gravity_scale,
            linear_damping: r.linear_damping,
            angular_damping: r.angular_damping,
            rotates: r.rotates,
            velocity: r.velocity,
            angular_velocity: r.angular_velocity,
            grounded: r.grounded,
            can_sleep: r.can_sleep,
            sleeping: r.sleeping,
        }
    }
    fn raw(&self) -> sys::mge_rigid_body_desc {
        sys::mge_rigid_body_desc {
            shape: self.shape as _,
            half_extents: self.half_extents,
            radius: self.radius,
            height: self.height,
            mesh: self.mesh.map_or(std::ptr::null(), |m| m.raw.cast_const()),
            mass: self.mass,
            friction: self.friction,
            restitution: self.restitution,
            gravity_scale: self.gravity_scale,
            linear_damping: self.linear_damping,
            angular_damping: self.angular_damping,
            rotates: self.rotates,
            velocity: self.velocity,
            angular_velocity: self.angular_velocity,
            can_sleep: self.can_sleep,
            ..raw_default(self.shape)
        }
    }
}

/// Adds or replaces the entity's rigid body. Its Transform is the center of the body.
pub fn set_body(app: &mut App, entity: Entity, body: &BodyDesc) -> Result<()> {
    let raw = body.raw();
    check(unsafe { sys::mge_rigid_body_set_desc(app.raw, entity.0, &raw) })
}

/// The entity's rigid body as the last step left it.
pub fn body(app: &App, entity: Entity) -> Option<BodyDesc<'static>> {
    let mut raw = raw_default(Shape::Box);
    let r = unsafe { sys::mge_rigid_body_get_desc(app.raw, entity.0, &mut raw) };
    (r == sys::MGE_OK).then(|| BodyDesc::from_raw(&raw))
}

/// None keeps the current one.
pub fn set_velocity(
    app: &mut App,
    entity: Entity,
    linear: Option<[f32; 3]>,
    angular: Option<[f32; 3]>,
) -> Result<()> {
    let ptr = |v: &Option<[f32; 3]>| v.as_ref().map_or(std::ptr::null(), |v| v.as_ptr());
    check(unsafe {
        sys::mge_rigid_body_set_velocity(app.raw, entity.0, ptr(&linear), ptr(&angular))
    })
}

/// A hit, in kg·m/s, at a point in world space (None: at the center, without spin).
pub fn apply_impulse(
    app: &mut App,
    entity: Entity,
    impulse: [f32; 3],
    point: Option<[f32; 3]>,
) -> Result<()> {
    let at = point.as_ref().map_or(std::ptr::null(), |p| p.as_ptr());
    check(unsafe { sys::mge_rigid_body_apply_impulse(app.raw, entity.0, impulse.as_ptr(), at) })
}

/// Hits, velocities, contacts and new positions wake a body by themselves: this is for anything else.
pub fn wake(app: &mut App, entity: Entity) -> Result<()> {
    check(unsafe { sys::mge_rigid_body_wake(app.raw, entity.0) })
}

/// Moves the entities of an app that have a rigid body and a Transform.
pub struct PhysicsWorld {
    raw: *mut sys::mge_physics_world,
}

impl PhysicsWorld {
    /// `gravity` None = (0, -28, 0), the one of character controllers.
    pub fn new(gravity: Option<[f32; 3]>) -> Self {
        let raw = unsafe {
            sys::mge_physics_world_create(gravity.as_ref().map_or(std::ptr::null(), |g| g.as_ptr()))
        };
        Self { raw }
    }
    /// Small steps per step for bodies that rotate (4 by default, at least 1): more for tall stacks and fast
    /// spins.
    pub fn set_substeps(&mut self, substeps: i32) -> Result<()> {
        check(unsafe { sys::mge_physics_world_set_substeps(self.raw, substeps) })
    }
    /// Bodies that rotate sleep after `delay` seconds without going anywhere faster than `velocity` (0.05 m/s
    /// and 0.5 s by default). `velocity` 0 = never.
    pub fn set_sleep(&mut self, velocity: f32, delay: f32) -> Result<()> {
        check(unsafe { sys::mge_physics_world_set_sleep(self.raw, velocity, delay) })
    }
    /// How many sleep, after the last step
    pub fn sleeping_count(&self) -> usize {
        unsafe { sys::mge_physics_world_sleeping_count(self.raw) as usize }
    }
    /// Call it from `fixed_update`. Bodies also collide with the solid blocks of `voxels`.
    pub fn step(&mut self, app: &mut App, voxels: Option<&mut VoxelWorld>, dt: f32) -> Result<()> {
        let voxels = voxels.map_or(std::ptr::null_mut(), |v| v.raw);
        check(unsafe { sys::mge_physics_world_step(self.raw, app.raw, voxels, dt) })
    }
}

impl Drop for PhysicsWorld {
    fn drop(&mut self) {
        unsafe { sys::mge_physics_world_destroy(self.raw) }
    }
}
