//! Jolt physics (#383): optional, present when the engine was built with `-DMGE_WITH_JOLT=ON`
//! ([`available`]). Worlds are independent of apps, single-threaded and deterministic.

use crate::{check, sys, App, Entity, Result};

/// Whether the engine was built with Jolt; without it [`JoltWorld::new`] returns None.
pub fn available() -> bool {
    unsafe { sys::mge_jolt_available() }
}

/// A body in a [`JoltWorld`].
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Body(pub u32);

/// A joint in a [`JoltWorld`].
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Joint(pub u32);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Shape {
    Box = 0,
    Sphere = 1,
    /// Along local y: radius + half_height of the cylinder part
    Capsule = 2,
    Cylinder = 3,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Motion {
    Static = 0,
    Kinematic = 1,
    Dynamic = 2,
}

/// How a body is built; the default is a dynamic 1 m box.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct BodyDesc {
    pub shape: Shape,
    pub motion: Motion,
    /// Box
    pub half_extents: [f32; 3],
    /// Sphere, capsule, cylinder
    pub radius: f32,
    /// Capsule, cylinder
    pub half_height: f32,
    /// kg; 0 = from the volume at 1000 kg/m³
    pub mass: f32,
    pub friction: f32,
    pub restitution: f32,
    pub linear_damping: f32,
    pub angular_damping: f32,
    pub gravity_factor: f32,
    /// Reports contacts but doesn't collide
    pub sensor: bool,
    /// Against tunnelling (fast projectiles)
    pub continuous: bool,
    pub user_data: u32,
    /// Bodies sharing a non-zero group never collide
    pub collision_group: u32,
}

impl Default for BodyDesc {
    fn default() -> Self {
        let r = raw_body_default();
        Self {
            shape: if r.shape == sys::MGE_JOLT_SPHERE {
                Shape::Sphere
            } else {
                Shape::Box
            },
            motion: Motion::Dynamic,
            half_extents: r.half_extents,
            radius: r.radius,
            half_height: r.half_height,
            mass: r.mass,
            friction: r.friction,
            restitution: r.restitution,
            linear_damping: r.linear_damping,
            angular_damping: r.angular_damping,
            gravity_factor: r.gravity_factor,
            sensor: r.sensor,
            continuous: r.continuous,
            user_data: r.user_data,
            collision_group: r.collision_group,
        }
    }
}

fn raw_body_default() -> sys::mge_jolt_body_desc {
    // SAFETY: a zeroed POD struct filled by the C API
    let mut raw: sys::mge_jolt_body_desc = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_jolt_body_desc>();
    unsafe { sys::mge_jolt_body_desc_default(&mut raw) };
    raw.struct_size = std::mem::size_of::<sys::mge_jolt_body_desc>();
    raw
}

impl BodyDesc {
    fn raw(&self) -> sys::mge_jolt_body_desc {
        sys::mge_jolt_body_desc {
            shape: self.shape as _,
            motion: self.motion as _,
            half_extents: self.half_extents,
            radius: self.radius,
            half_height: self.half_height,
            mass: self.mass,
            friction: self.friction,
            restitution: self.restitution,
            linear_damping: self.linear_damping,
            angular_damping: self.angular_damping,
            gravity_factor: self.gravity_factor,
            sensor: self.sensor,
            continuous: self.continuous,
            user_data: self.user_data,
            collision_group: self.collision_group,
            ..raw_body_default()
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum JointType {
    Fixed = 0,
    /// Around `axis` through `anchor`; limits in radians
    Hinge = 1,
    /// Along `axis`; limits in metres
    Slider = 2,
    Ball = 3,
    /// Between `anchor` (on a) and `anchor_b` (on b); limits in metres
    Distance = 4,
}

/// How a joint is built (anchors in world space); start from [`JointDesc::new`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct JointDesc {
    pub kind: JointType,
    pub anchor: [f32; 3],
    pub axis: [f32; 3],
    pub anchor_b: [f32; 3],
    pub min_limit: f32,
    pub max_limit: f32,
    pub motor: bool,
    /// rad/s or m/s
    pub motor_speed: f32,
    /// N·m or N
    pub max_motor_force: f32,
    /// 0 = unbreakable
    pub break_force: f32,
}

fn raw_joint_default(kind: JointType) -> sys::mge_jolt_joint_desc {
    // SAFETY: as above
    let mut raw: sys::mge_jolt_joint_desc = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_jolt_joint_desc>();
    unsafe { sys::mge_jolt_joint_desc_default(&mut raw, kind as _) };
    raw.struct_size = std::mem::size_of::<sys::mge_jolt_joint_desc>();
    raw
}

impl JointDesc {
    /// The engine's defaults for a joint type.
    pub fn new(kind: JointType) -> Self {
        let r = raw_joint_default(kind);
        Self {
            kind,
            anchor: r.anchor,
            axis: r.axis,
            anchor_b: r.anchor_b,
            min_limit: r.min_limit,
            max_limit: r.max_limit,
            motor: r.motor,
            motor_speed: r.motor_speed,
            max_motor_force: r.max_motor_force,
            break_force: r.break_force,
        }
    }
    fn raw(&self) -> sys::mge_jolt_joint_desc {
        sys::mge_jolt_joint_desc {
            anchor: self.anchor,
            axis: self.axis,
            anchor_b: self.anchor_b,
            min_limit: self.min_limit,
            max_limit: self.max_limit,
            motor: self.motor,
            motor_speed: self.motor_speed,
            max_motor_force: self.max_motor_force,
            break_force: self.break_force,
            ..raw_joint_default(self.kind)
        }
    }
}

/// A raycast hit.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RayHit {
    pub body: Body,
    pub distance: f32,
    pub point: [f32; 3],
    pub normal: [f32; 3],
}

fn valid(id: u32) -> Option<u32> {
    (id != sys::MGE_JOLT_INVALID).then_some(id)
}

/// A Jolt physics world.
pub struct JoltWorld {
    raw: *mut sys::mge_jolt_world,
}

impl JoltWorld {
    /// None without Jolt. `gravity` None = (0, -9.81, 0).
    pub fn new(gravity: Option<[f32; 3]>) -> Option<Self> {
        let raw = unsafe {
            sys::mge_jolt_world_create(gravity.as_ref().map_or(std::ptr::null(), |g| g.as_ptr()))
        };
        (!raw.is_null()).then_some(Self { raw })
    }
    pub fn step(&mut self, dt: f32) {
        unsafe { sys::mge_jolt_world_step(self.raw, dt) }
    }
    /// Creates the bodies of entities given a component ([`set_component`]), steps, and writes dynamic bodies
    /// back to their Transforms (call it from `fixed_update`).
    pub fn step_app(&mut self, app: &mut App, dt: f32) {
        unsafe { sys::mge_jolt_world_step_app(self.raw, app.raw, dt) }
    }
    pub fn body_count(&self) -> u32 {
        unsafe { sys::mge_jolt_world_body_count(self.raw) }
    }
    /// `rotation` None = identity (quaternion x, y, z, w).
    pub fn add_body(
        &mut self,
        desc: &BodyDesc,
        position: [f32; 3],
        rotation: Option<[f32; 4]>,
    ) -> Option<Body> {
        let raw = desc.raw();
        let id = unsafe {
            sys::mge_jolt_body_add(
                self.raw,
                &raw,
                position.as_ptr(),
                rotation.as_ref().map_or(std::ptr::null(), |r| r.as_ptr()),
            )
        };
        valid(id).map(Body)
    }
    pub fn remove_body(&mut self, body: Body) {
        unsafe { sys::mge_jolt_body_remove(self.raw, body.0) }
    }
    /// Position and rotation (x, y, z, w).
    pub fn transform(&self, body: Body) -> Result<([f32; 3], [f32; 4])> {
        let (mut p, mut q) = ([0.0; 3], [0.0; 4]);
        check(unsafe {
            sys::mge_jolt_body_get_transform(self.raw, body.0, p.as_mut_ptr(), q.as_mut_ptr())
        })?;
        Ok((p, q))
    }
    pub fn set_transform(
        &mut self,
        body: Body,
        position: [f32; 3],
        rotation: [f32; 4],
    ) -> Result<()> {
        check(unsafe {
            sys::mge_jolt_body_set_transform(self.raw, body.0, position.as_ptr(), rotation.as_ptr())
        })
    }
    pub fn velocity(&self, body: Body) -> Result<[f32; 3]> {
        let mut v = [0.0; 3];
        check(unsafe { sys::mge_jolt_body_get_velocity(self.raw, body.0, v.as_mut_ptr()) })?;
        Ok(v)
    }
    pub fn set_velocity(&mut self, body: Body, linear: [f32; 3]) -> Result<()> {
        check(unsafe { sys::mge_jolt_body_set_velocity(self.raw, body.0, linear.as_ptr()) })
    }
    pub fn add_impulse(&mut self, body: Body, impulse: [f32; 3]) -> Result<()> {
        check(unsafe { sys::mge_jolt_body_add_impulse(self.raw, body.0, impulse.as_ptr()) })
    }
    pub fn add_force(&mut self, body: Body, force: [f32; 3]) -> Result<()> {
        check(unsafe { sys::mge_jolt_body_add_force(self.raw, body.0, force.as_ptr()) })
    }
    /// `b` None attaches `a` to the world.
    pub fn add_joint(&mut self, a: Body, b: Option<Body>, desc: &JointDesc) -> Option<Joint> {
        let raw = desc.raw();
        let id = unsafe {
            sys::mge_jolt_joint_add(
                self.raw,
                a.0,
                b.map_or(sys::MGE_JOLT_INVALID, |b| b.0),
                &raw,
            )
        };
        valid(id).map(Joint)
    }
    pub fn remove_joint(&mut self, joint: Joint) {
        unsafe { sys::mge_jolt_joint_remove(self.raw, joint.0) }
    }
    /// Hinge angle (radians) or slider position (metres) since creation; 0 for other joints.
    pub fn joint_position(&self, joint: Joint) -> f32 {
        unsafe { sys::mge_jolt_joint_position(self.raw, joint.0) }
    }
    pub fn joint_broken(&self, joint: Joint) -> bool {
        unsafe { sys::mge_jolt_joint_is_broken(self.raw, joint.0) }
    }
    pub fn raycast(
        &self,
        origin: [f32; 3],
        direction: [f32; 3],
        max_distance: f32,
    ) -> Option<RayHit> {
        // SAFETY: a zeroed POD struct filled by the C API
        let mut hit: sys::mge_jolt_ray_hit = unsafe { std::mem::zeroed() };
        unsafe {
            sys::mge_jolt_raycast(
                self.raw,
                origin.as_ptr(),
                direction.as_ptr(),
                max_distance,
                &mut hit,
            )
        }
        .then_some(RayHit {
            body: Body(hit.body),
            distance: hit.distance,
            point: hit.point,
            normal: hit.normal,
        })
    }
}

impl Drop for JoltWorld {
    fn drop(&mut self) {
        unsafe { sys::mge_jolt_world_destroy(self.raw) }
    }
}

/// Gives an entity a body, created at its Transform by the next [`JoltWorld::step_app`].
pub fn set_component(app: &mut App, entity: Entity, desc: &BodyDesc) -> Result<()> {
    let raw = desc.raw();
    check(unsafe { sys::mge_jolt_component_set(app.raw, entity.0, &raw) })
}

/// The body created for an entity's component, once stepped.
pub fn component_body(app: &mut App, entity: Entity) -> Option<Body> {
    valid(unsafe { sys::mge_jolt_component_body(app.raw, entity.0) }).map(Body)
}
