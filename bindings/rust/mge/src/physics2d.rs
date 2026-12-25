//! 2D rigid bodies (#510): boxes, circles, capsules and convex polygons in the xy plane of their Transform,
//! y down, that roll, stack and hang from joints, against each other and tiles. Headless and deterministic.
//! Angles and spins are around z, clockwise on screen.

use crate::physics::Joint;
use crate::{check, sys, App, Entity, Result};

/// The most corners of a polygon
pub const MAX_CORNERS: usize = sys::MGE_POLYGON2D_MAX_CORNERS as usize;

#[derive(Debug, Clone, PartialEq)]
pub enum Shape2D {
    Box {
        half_extents: [f32; 2],
    },
    Circle {
        radius: f32,
    },
    /// Along local y; `height` with both caps
    Capsule {
        radius: f32,
        height: f32,
    },
    /// The convex hull of 3 to [`MAX_CORNERS`] points
    Polygon(Vec<[f32; 2]>),
}

/// A 2D collider and body; start from [`BodyDesc2D::new`].
#[derive(Debug, Clone, PartialEq)]
pub struct BodyDesc2D {
    pub shape: Shape2D,
    /// From the Transform to the shape
    pub offset: [f32; 2],
    /// Bits: the layers it is on
    pub layer: u32,
    /// Bits: the layers it interacts with
    pub mask: u32,
    /// Stops nothing: see [`PhysicsWorld2D::trigger_events`]
    pub is_trigger: bool,
    /// A box with mass 0: only stops what comes from above
    pub one_way: bool,
    pub rotates: bool,
    /// 0 = nothing moves it but the game, through its Transform, and it pushes what is on it
    pub mass: f32,
    pub friction: f32,
    pub restitution: f32,
    pub gravity_scale: f32,
    pub linear_damping: f32,
    pub angular_damping: f32,
    pub velocity: [f32; 2],
    /// rad/s
    pub angular_velocity: f32,
    /// Only read: resting on something after the last step
    pub grounded: bool,
    /// At rest, it costs nothing until something disturbs it
    pub can_sleep: bool,
    /// Only read
    pub sleeping: bool,
}

fn raw_default(shape: u32) -> sys::mge_body2d_desc {
    // SAFETY: a zeroed POD struct filled by the C API, which also sets struct_size
    let mut raw: sys::mge_body2d_desc = unsafe { std::mem::zeroed() };
    unsafe { sys::mge_body2d_desc_default(&mut raw, shape as _) };
    raw
}

impl BodyDesc2D {
    /// Of mass 1, that rotates, on layer 1 and in contact with all.
    pub fn new(shape: Shape2D) -> Self {
        let mut body = Self::from_raw(&raw_default(sys::MGE_SHAPE2D_BOX as _));
        body.shape = shape;
        body
    }

    fn from_raw(r: &sys::mge_body2d_desc) -> Self {
        Self {
            shape: match r.shape {
                sys::MGE_SHAPE2D_CIRCLE => Shape2D::Circle { radius: r.radius },
                sys::MGE_SHAPE2D_CAPSULE => Shape2D::Capsule {
                    radius: r.radius,
                    height: r.height,
                },
                sys::MGE_SHAPE2D_POLYGON => Shape2D::Polygon(
                    r.corners
                        .chunks_exact(2)
                        .take(r.corner_count as usize)
                        .map(|c| [c[0], c[1]])
                        .collect(),
                ),
                _ => Shape2D::Box {
                    half_extents: r.half_extents,
                },
            },
            offset: r.offset,
            layer: r.layer,
            mask: r.mask,
            is_trigger: r.is_trigger,
            one_way: r.one_way,
            rotates: r.rotates,
            mass: r.mass,
            friction: r.friction,
            restitution: r.restitution,
            gravity_scale: r.gravity_scale,
            linear_damping: r.linear_damping,
            angular_damping: r.angular_damping,
            velocity: r.velocity,
            angular_velocity: r.angular_velocity,
            grounded: r.grounded,
            can_sleep: r.can_sleep,
            sleeping: r.sleeping,
        }
    }

    fn raw(&self) -> sys::mge_body2d_desc {
        let mut raw = match &self.shape {
            Shape2D::Box { half_extents } => sys::mge_body2d_desc {
                half_extents: *half_extents,
                ..raw_default(sys::MGE_SHAPE2D_BOX as _)
            },
            Shape2D::Circle { radius } => sys::mge_body2d_desc {
                radius: *radius,
                ..raw_default(sys::MGE_SHAPE2D_CIRCLE as _)
            },
            Shape2D::Capsule { radius, height } => sys::mge_body2d_desc {
                radius: *radius,
                height: *height,
                ..raw_default(sys::MGE_SHAPE2D_CAPSULE as _)
            },
            Shape2D::Polygon(corners) => {
                let mut raw = raw_default(sys::MGE_SHAPE2D_POLYGON as _);
                // With too many, none: the call reports it
                if corners.len() <= MAX_CORNERS {
                    raw.corner_count = corners.len() as i32;
                    for (to, from) in raw.corners.chunks_exact_mut(2).zip(corners) {
                        to.copy_from_slice(from);
                    }
                }
                raw
            }
        };
        raw.offset = self.offset;
        raw.layer = self.layer;
        raw.mask = self.mask;
        raw.is_trigger = self.is_trigger;
        raw.one_way = self.one_way;
        raw.rotates = self.rotates;
        raw.mass = self.mass;
        raw.friction = self.friction;
        raw.restitution = self.restitution;
        raw.gravity_scale = self.gravity_scale;
        raw.linear_damping = self.linear_damping;
        raw.angular_damping = self.angular_damping;
        raw.velocity = self.velocity;
        raw.angular_velocity = self.angular_velocity;
        raw.can_sleep = self.can_sleep;
        raw
    }
}

/// Adds or replaces the entity's 2D collider and body.
pub fn set_body(app: &mut App, entity: Entity, body: &BodyDesc2D) -> Result<()> {
    let raw = body.raw();
    check(unsafe { sys::mge_body2d_set_desc(app.raw, entity.0, &raw) })
}

/// The entity's body as the last step left it.
pub fn body(app: &App, entity: Entity) -> Option<BodyDesc2D> {
    let mut raw = raw_default(sys::MGE_SHAPE2D_BOX as _);
    let r = unsafe { sys::mge_body2d_get_desc(app.raw, entity.0, &mut raw) };
    (r == sys::MGE_OK).then(|| BodyDesc2D::from_raw(&raw))
}

pub fn remove_body(app: &mut App, entity: Entity) {
    unsafe { sys::mge_body2d_remove(app.raw, entity.0) }
}

/// None keeps the current one.
pub fn set_velocity(
    app: &mut App,
    entity: Entity,
    linear: Option<[f32; 2]>,
    angular: Option<f32>,
) -> Result<()> {
    let linear = linear.as_ref().map_or(std::ptr::null(), |v| v.as_ptr());
    let angular = angular.as_ref().map_or(std::ptr::null(), |v| v as *const _);
    check(unsafe { sys::mge_body2d_set_velocity(app.raw, entity.0, linear, angular) })
}

/// A hit, in mass × speed, at a point of the world (None: at the center of mass, without spin).
pub fn apply_impulse(
    app: &mut App,
    entity: Entity,
    impulse: [f32; 2],
    point: Option<[f32; 2]>,
) -> Result<()> {
    let at = point.as_ref().map_or(std::ptr::null(), |p| p.as_ptr());
    check(unsafe { sys::mge_body2d_apply_impulse(app.raw, entity.0, impulse.as_ptr(), at) })
}

/// Hits, velocities, contacts and new positions wake a body by themselves: this is for anything else.
pub fn wake(app: &mut App, entity: Entity) -> Result<()> {
    check(unsafe { sys::mge_body2d_wake(app.raw, entity.0) })
}

/// Of [`PhysicsWorld2D::set_tiles`]. Up and down: towards the right.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(u8)]
pub enum Tile2D {
    #[default]
    Empty = 0,
    Solid = 1,
    /// Only stops what comes from above
    OneWay = 2,
    SlopeUp = 3,
    SlopeDown = 4,
    /// Half as steep: two tiles each
    SlopeUpLow = 5,
    SlopeUpHigh = 6,
    SlopeDownHigh = 7,
    SlopeDownLow = 8,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RaycastHit2D {
    /// None: a tile
    pub entity: Option<Entity>,
    pub point: [f32; 2],
    pub normal: [f32; 2],
    pub distance: f32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct TriggerEvent2D {
    pub trigger: Entity,
    pub other: Entity,
    /// false: it left
    pub entered: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum JointType2D {
    Weld = 0,
    /// Around `anchor`; limits in radians
    Revolute = 1,
    /// Between `anchor` (on a) and `anchor_b` (on b); limits below 0 = the distance now
    Distance = 2,
}

/// How a joint is built (anchors in world space); start from [`JointDesc2D::new`].
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct JointDesc2D {
    pub kind: JointType2D,
    pub anchor: [f32; 2],
    pub anchor_b: [f32; 2],
    pub min_limit: f32,
    pub max_limit: f32,
    /// Revolute
    pub motor: bool,
    /// rad/s
    pub motor_speed: f32,
    pub max_motor_torque: f32,
    /// 0 = unbreakable
    pub break_force: f32,
    /// Distance, in Hz: above 0 it is a spring
    pub frequency: f32,
    /// Distance: 0 to 1
    pub damping: f32,
    /// Whether the two bodies also collide with each other
    pub collide_connected: bool,
}

fn raw_joint_default(kind: JointType2D) -> sys::mge_joint2d_desc {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_joint2d_desc = unsafe { std::mem::zeroed() };
    unsafe { sys::mge_joint2d_desc_default(&mut raw, kind as _) };
    raw
}

impl JointDesc2D {
    /// The engine's defaults for a joint type.
    pub fn new(kind: JointType2D) -> Self {
        let r = raw_joint_default(kind);
        Self {
            kind,
            anchor: r.anchor,
            anchor_b: r.anchor_b,
            min_limit: r.min_limit,
            max_limit: r.max_limit,
            motor: r.motor,
            motor_speed: r.motor_speed,
            max_motor_torque: r.max_motor_torque,
            break_force: r.break_force,
            frequency: r.frequency,
            damping: r.damping,
            collide_connected: r.collide_connected,
        }
    }
    fn raw(&self) -> sys::mge_joint2d_desc {
        sys::mge_joint2d_desc {
            anchor: self.anchor,
            anchor_b: self.anchor_b,
            min_limit: self.min_limit,
            max_limit: self.max_limit,
            motor: self.motor,
            motor_speed: self.motor_speed,
            max_motor_torque: self.max_motor_torque,
            break_force: self.break_force,
            frequency: self.frequency,
            damping: self.damping,
            collide_connected: self.collide_connected,
            ..raw_joint_default(self.kind)
        }
    }
}

/// Moves the entities of an app that have a 2D body and a Transform.
pub struct PhysicsWorld2D {
    raw: *mut sys::mge_physics2d_world,
}

impl PhysicsWorld2D {
    /// `gravity` None = (0, 35)
    pub fn new(gravity: Option<[f32; 2]>) -> Self {
        let gravity = gravity.as_ref().map_or(std::ptr::null(), |g| g.as_ptr());
        Self {
            raw: unsafe { sys::mge_physics2d_world_create(gravity) },
        }
    }
    /// Small steps per step (4 by default, at least 1): more for tall stacks and heavy loads on chains.
    pub fn set_substeps(&mut self, substeps: i32) -> Result<()> {
        check(unsafe { sys::mge_physics2d_world_set_substeps(self.raw, substeps) })
    }
    /// Size of a common body (1 by default): 32 or so if the world is in pixels.
    pub fn set_unit(&mut self, unit: f32) -> Result<()> {
        check(unsafe { sys::mge_physics2d_world_set_unit(self.raw, unit) })
    }
    /// Bodies sleep after `delay` seconds without going anywhere faster than `velocity` (0.05 units/s and
    /// 0.5 s by default). `velocity` 0 = never.
    pub fn set_sleep(&mut self, velocity: f32, delay: f32) -> Result<()> {
        check(unsafe { sys::mge_physics2d_world_set_sleep(self.raw, velocity, delay) })
    }
    /// How many sleep, after the last step
    pub fn sleeping_count(&self) -> usize {
        unsafe { sys::mge_physics2d_world_sleeping_count(self.raw) as usize }
    }
    /// Ground of rows of `width` tiles, from the top. The first one covers from the origin to `tile_size`;
    /// there is nothing around them. An empty slice removes them.
    pub fn set_tiles(&mut self, tiles: &[Tile2D], width: usize, tile_size: [f32; 2]) -> Result<()> {
        if tiles.is_empty() {
            return check(unsafe {
                sys::mge_physics2d_world_set_tiles(
                    self.raw,
                    std::ptr::null(),
                    0,
                    0,
                    std::ptr::null(),
                )
            });
        }
        assert!(width > 0 && tiles.len() % width == 0, "whole rows of tiles");
        let height = tiles.len() / width;
        check(unsafe {
            sys::mge_physics2d_world_set_tiles(
                self.raw,
                tiles.as_ptr().cast(),
                width as i32,
                height as i32,
                tile_size.as_ptr(),
            )
        })
    }
    /// Call it from `fixed_update`.
    pub fn step(&mut self, app: &mut App, dt: f32) -> Result<()> {
        check(unsafe { sys::mge_physics2d_world_step(self.raw, app.raw, dt) })
    }
    /// The nearest solid shape or tile, where they were after the last step. `mask`: layers of bodies to look
    /// for.
    pub fn raycast(
        &self,
        origin: [f32; 2],
        direction: [f32; 2],
        max_distance: f32,
        mask: u32,
    ) -> Option<RaycastHit2D> {
        // SAFETY: plain data, filled in by the call
        let mut hit: sys::mge_raycast2d_hit = unsafe { std::mem::zeroed() };
        let found = unsafe {
            sys::mge_physics2d_world_raycast(
                self.raw,
                origin.as_ptr(),
                direction.as_ptr(),
                max_distance,
                mask,
                &mut hit,
            )
        };
        let entity = Entity(hit.entity);
        found.then_some(RaycastHit2D {
            entity: (entity != Entity::NULL).then_some(entity),
            point: hit.point,
            normal: hit.normal,
            distance: hit.distance,
        })
    }
    /// What entered or left a trigger in the last step.
    pub fn trigger_events(&self) -> Vec<TriggerEvent2D> {
        let count = unsafe {
            sys::mge_physics2d_world_trigger_events(self.raw, std::ptr::null_mut(), 0) as usize
        };
        // SAFETY: plain data, filled in by the call
        let mut events: Vec<sys::mge_trigger2d_event> = vec![unsafe { std::mem::zeroed() }; count];
        unsafe {
            sys::mge_physics2d_world_trigger_events(self.raw, events.as_mut_ptr(), count as i32)
        };
        events
            .into_iter()
            .map(|e| TriggerEvent2D {
                trigger: Entity(e.trigger),
                other: Entity(e.other),
                entered: e.entered,
            })
            .collect()
    }
    /// Holds `a` and `b` together where they are now, or `a` to the world without a `b`. None if one of them
    /// isn't a solid 2D body or has no Transform.
    pub fn add_joint(
        &mut self,
        app: &mut App,
        a: Entity,
        b: Option<Entity>,
        desc: &JointDesc2D,
    ) -> Option<Joint> {
        let b = b.unwrap_or(Entity::NULL);
        let id = unsafe { sys::mge_joint2d_add(self.raw, app.raw, a.0, b.0, &desc.raw()) };
        (id != sys::MGE_JOINT_INVALID).then_some(Joint(id))
    }
    pub fn remove_joint(&mut self, joint: Joint) {
        unsafe { sys::mge_joint2d_remove(self.raw, joint.0) }
    }
    /// False once it was removed, broke or lost one of its bodies.
    pub fn joint_exists(&self, joint: Joint) -> bool {
        unsafe { sys::mge_joint2d_exists(self.raw, joint.0) }
    }
    /// `speed` in rad/s
    pub fn set_motor(&mut self, joint: Joint, enabled: bool, speed: f32) -> Result<()> {
        check(unsafe { sys::mge_joint2d_set_motor(self.raw, joint.0, enabled, speed) })
    }
    /// Radians that a revolute joint has turned since creation; 0 for the others.
    pub fn joint_angle(&self, joint: Joint) -> f32 {
        unsafe { sys::mge_joint2d_angle(self.raw, joint.0) }
    }
    /// Those that broke in the last step.
    pub fn broken_joints(&self) -> Vec<Joint> {
        let count = unsafe {
            sys::mge_physics2d_world_broken_joints(self.raw, std::ptr::null_mut(), 0) as usize
        };
        let mut joints = vec![0; count];
        unsafe {
            sys::mge_physics2d_world_broken_joints(self.raw, joints.as_mut_ptr(), count as i32)
        };
        joints.into_iter().map(Joint).collect()
    }
}

impl Drop for PhysicsWorld2D {
    fn drop(&mut self) {
        unsafe { sys::mge_physics2d_world_destroy(self.raw) }
    }
}
