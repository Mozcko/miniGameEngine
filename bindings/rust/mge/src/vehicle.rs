//! Cars and other vehicles with wheels (#511) on top of rigid bodies, and a camera that follows them. A
//! [`PhysicsWorld`](crate::physics::PhysicsWorld) drives them in its step.

use crate::{check, sys, App, Entity, Result};

/// Which wheels the engine moves.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u32)]
pub enum Drive {
    Rear = 0,
    Front = 1,
    All = 2,
}

/// A wheel; [`car_wheels`] makes four.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Wheel {
    /// Where its center is with the spring fully compressed, in the space of the body (-z is forward)
    pub attach: [f32; 3],
    pub radius: f32,
    /// Travel of the center below `attach`
    pub suspension_length: f32,
    /// Share of the steering angle: 1 = front wheels, -0.3 = rear
    pub steering: f32,
    /// The engine moves it
    pub driven: bool,
    /// The handbrake locks it
    pub handbrake: bool,
    /// Force that it stands, in times its load
    pub grip: f32,
}

impl Wheel {
    fn from_raw(r: &sys::mge_vehicle_wheel) -> Self {
        Self {
            attach: r.attach,
            radius: r.radius,
            suspension_length: r.suspension_length,
            steering: r.steering,
            driven: r.driven,
            handbrake: r.handbrake,
            grip: r.grip,
        }
    }
    fn raw(&self) -> sys::mge_vehicle_wheel {
        sys::mge_vehicle_wheel {
            struct_size: std::mem::size_of::<sys::mge_vehicle_wheel>(),
            attach: self.attach,
            radius: self.radius,
            suspension_length: self.suspension_length,
            steering: self.steering,
            driven: self.driven,
            handbrake: self.handbrake,
            grip: self.grip,
        }
    }
}

impl Default for Wheel {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_vehicle_wheel = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_vehicle_wheel_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

/// Engine, brakes, steering, suspension and tires; `Default` = the engine's defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VehicleDesc {
    /// m/s² from standstill; less and less up to `top_speed`
    pub acceleration: f32,
    /// m/s
    pub top_speed: f32,
    /// m/s
    pub reverse_speed: f32,
    /// m/s²
    pub braking: f32,
    /// m/s² that it loses without throttle
    pub coasting: f32,
    /// The engine doesn't make the wheels slide
    pub traction_control: bool,
    /// Neither do the brakes
    pub anti_lock: bool,
    /// Without throttle, it brakes when it's almost stopped
    pub auto_hold: bool,
    /// Radians
    pub max_steer: f32,
    /// Radians per second
    pub steer_speed: f32,
    /// At speed, turns the wheels no more than the grip can use
    pub steer_assist: bool,
    /// Hz: 1.5 is soft, 4 hard
    pub suspension_frequency: f32,
    /// 1 = doesn't bounce
    pub suspension_damping: f32,
    /// More = lazier tires
    pub peak_slip: f32,
    /// Share of the grip left when a tire slides: less = drifts more
    pub slide_grip: f32,
    /// 0 = may tip over, 1 = never
    pub stability: f32,
    /// Extra weight at top speed, in times its own
    pub downforce: f32,
}

impl VehicleDesc {
    fn from_raw(r: &sys::mge_vehicle_desc) -> Self {
        Self {
            acceleration: r.acceleration,
            top_speed: r.top_speed,
            reverse_speed: r.reverse_speed,
            braking: r.braking,
            coasting: r.coasting,
            traction_control: r.traction_control,
            anti_lock: r.anti_lock,
            auto_hold: r.auto_hold,
            max_steer: r.max_steer,
            steer_speed: r.steer_speed,
            steer_assist: r.steer_assist,
            suspension_frequency: r.suspension_frequency,
            suspension_damping: r.suspension_damping,
            peak_slip: r.peak_slip,
            slide_grip: r.slide_grip,
            stability: r.stability,
            downforce: r.downforce,
        }
    }
    fn raw(&self) -> sys::mge_vehicle_desc {
        sys::mge_vehicle_desc {
            struct_size: std::mem::size_of::<sys::mge_vehicle_desc>(),
            acceleration: self.acceleration,
            top_speed: self.top_speed,
            reverse_speed: self.reverse_speed,
            braking: self.braking,
            coasting: self.coasting,
            traction_control: self.traction_control,
            anti_lock: self.anti_lock,
            auto_hold: self.auto_hold,
            max_steer: self.max_steer,
            steer_speed: self.steer_speed,
            steer_assist: self.steer_assist,
            suspension_frequency: self.suspension_frequency,
            suspension_damping: self.suspension_damping,
            peak_slip: self.peak_slip,
            slide_grip: self.slide_grip,
            stability: self.stability,
            downforce: self.downforce,
        }
    }
}

impl Default for VehicleDesc {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_vehicle_desc = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_vehicle_desc_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

/// The four wheels of a car: `track` between left and right, `wheelbase` between front and rear, attached at
/// `height` over the center of the body. Front left, front right, rear left, rear right; the front ones steer.
pub fn car_wheels(
    track: f32,
    wheelbase: f32,
    height: f32,
    wheel_radius: f32,
    drive: Drive,
) -> [Wheel; 4] {
    // SAFETY: plain data, filled in by the call
    let mut raw: [sys::mge_vehicle_wheel; 4] = unsafe { std::mem::zeroed() };
    unsafe {
        sys::mge_vehicle_car_wheels(
            track,
            wheelbase,
            height,
            wheel_radius,
            drive as _,
            raw.as_mut_ptr(),
        )
    };
    raw.map(|w| Wheel::from_raw(&w))
}

/// Adds or replaces the entity's vehicle; it also needs a Transform and a rigid body that rotates.
pub fn set_vehicle(
    app: &mut App,
    entity: Entity,
    desc: &VehicleDesc,
    wheels: &[Wheel],
) -> Result<()> {
    let raw: Vec<_> = wheels.iter().map(Wheel::raw).collect();
    check(unsafe { sys::mge_vehicle_set(app.raw, entity.0, &desc.raw(), raw.as_ptr(), raw.len()) })
}

/// Changes everything but the wheels, which stay as they are: also while it drives.
pub fn set_desc(app: &mut App, entity: Entity, desc: &VehicleDesc) -> Result<()> {
    check(unsafe { sys::mge_vehicle_set(app.raw, entity.0, &desc.raw(), std::ptr::null(), 0) })
}

pub fn has_vehicle(app: &App, entity: Entity) -> bool {
    unsafe { sys::mge_vehicle_has(app.raw, entity.0) }
}

pub fn remove_vehicle(app: &mut App, entity: Entity) {
    unsafe { sys::mge_vehicle_remove(app.raw, entity.0) }
}

/// What the driver does.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Input {
    /// -1 to 1; against the movement it brakes first
    pub throttle: f32,
    /// 0 to 1
    pub brake: f32,
    /// -1 to 1, right is positive
    pub steer: f32,
    /// 0 to 1
    pub handbrake: f32,
}

/// It stays until the next call.
pub fn set_input(app: &mut App, entity: Entity, input: Input) -> Result<()> {
    let i = input;
    check(unsafe {
        sys::mge_vehicle_set_input(app.raw, entity.0, i.throttle, i.brake, i.steer, i.handbrake)
    })
}

/// What a wheel (None = all) drives on: 1.2 asphalt, 0.6 grass, 0.15 ice.
pub fn set_grip(app: &mut App, entity: Entity, wheel: Option<usize>, grip: f32) -> Result<()> {
    let wheel = wheel.map_or(-1, |w| i32::try_from(w).unwrap_or(i32::MAX));
    check(unsafe { sys::mge_vehicle_set_grip(app.raw, entity.0, wheel, grip) })
}

/// A vehicle after the last step.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VehicleState {
    /// m/s forward
    pub speed: f32,
    pub wheel_count: usize,
    pub grounded_wheels: usize,
}

pub fn state(app: &App, entity: Entity) -> Option<VehicleState> {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_vehicle_state = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_vehicle_state>();
    let r = unsafe { sys::mge_vehicle_get_state(app.raw, entity.0, &mut raw) };
    (r == sys::MGE_OK).then_some(VehicleState {
        speed: raw.speed,
        wheel_count: raw.wheel_count as usize,
        grounded_wheels: raw.grounded_wheels as usize,
    })
}

/// A wheel after the last step.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct WheelState {
    /// World space, to draw it: the wheel turns around its local x axis
    pub position: [f32; 3],
    /// x, y, z, w
    pub rotation: [f32; 4],
    pub grounded: bool,
    /// The body under it; None = voxels, or nothing
    pub ground: Option<Entity>,
    pub contact_point: [f32; 3],
    pub contact_normal: [f32; 3],
    /// Of the spring
    pub length: f32,
    /// Radians, right is positive
    pub steer_angle: f32,
    /// rad/s, forward is positive
    pub spin: f32,
    /// N
    pub load: f32,
    /// m/s at which the tire slides: marks, smoke, sound
    pub skid: f32,
}

/// None if there is no such vehicle or wheel.
pub fn wheel(app: &App, entity: Entity, wheel: usize) -> Option<WheelState> {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_vehicle_wheel_state = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_vehicle_wheel_state>();
    let index = i32::try_from(wheel).ok()?;
    let r = unsafe { sys::mge_vehicle_get_wheel(app.raw, entity.0, index, &mut raw) };
    let ground = Entity(raw.ground);
    (r == sys::MGE_OK).then_some(WheelState {
        position: raw.position,
        rotation: raw.rotation,
        grounded: raw.grounded,
        ground: (ground != Entity::NULL).then_some(ground),
        contact_point: raw.contact_point,
        contact_normal: raw.contact_normal,
        length: raw.length,
        steer_angle: raw.steer_angle,
        spin: raw.spin,
        load: raw.load,
        skid: raw.skid,
    })
}

/// Settings of a [`ChaseCamera`]; `Default` = the engine's defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ChaseConfig {
    /// Behind the target
    pub distance: f32,
    /// Over it
    pub height: f32,
    /// Of the point it looks at, over the target
    pub look_height: f32,
    /// And how far in front of it
    pub look_ahead: f32,
    /// 1/s; 0 or less snaps
    pub turn_smoothing: f32,
    /// 1/s: less = bumps are seen less
    pub height_smoothing: f32,
    /// 0 = looks where the target points, 1 = where it goes
    pub follow_velocity: f32,
    /// How much it goes along with hills, 0 to 1
    pub slope: f32,
    /// Degrees, vertical
    pub fov: f32,
    /// At `fast_speed`
    pub fast_fov: f32,
    /// Farther at `fast_speed`
    pub fast_distance: f32,
    /// m/s
    pub fast_speed: f32,
    /// 1/s
    pub speed_smoothing: f32,
}

impl ChaseConfig {
    fn from_raw(r: &sys::mge_chase_config) -> Self {
        Self {
            distance: r.distance,
            height: r.height,
            look_height: r.look_height,
            look_ahead: r.look_ahead,
            turn_smoothing: r.turn_smoothing,
            height_smoothing: r.height_smoothing,
            follow_velocity: r.follow_velocity,
            slope: r.slope,
            fov: r.fov,
            fast_fov: r.fast_fov,
            fast_distance: r.fast_distance,
            fast_speed: r.fast_speed,
            speed_smoothing: r.speed_smoothing,
        }
    }
    fn raw(&self) -> sys::mge_chase_config {
        sys::mge_chase_config {
            struct_size: std::mem::size_of::<sys::mge_chase_config>(),
            distance: self.distance,
            height: self.height,
            look_height: self.look_height,
            look_ahead: self.look_ahead,
            turn_smoothing: self.turn_smoothing,
            height_smoothing: self.height_smoothing,
            follow_velocity: self.follow_velocity,
            slope: self.slope,
            fov: self.fov,
            fast_fov: self.fast_fov,
            fast_distance: self.fast_distance,
            fast_speed: self.fast_speed,
            speed_smoothing: self.speed_smoothing,
        }
    }
}

impl Default for ChaseConfig {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_chase_config = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_chase_config_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

/// Follows a vehicle from behind: it turns after it with some delay, and sees farther the faster it goes.
pub struct ChaseCamera {
    raw: *mut sys::mge_chase_camera,
}

impl ChaseCamera {
    pub fn new(config: &ChaseConfig) -> Self {
        let raw = unsafe { sys::mge_chase_camera_create(&config.raw()) };
        assert!(!raw.is_null(), "mge_chase_camera_create failed");
        Self { raw }
    }
    /// Follows a target that points to its local -z, with a `rotation` x, y, z, w. dt 0 or less freezes it.
    pub fn update(&mut self, dt: f32, position: [f32; 3], rotation: [f32; 4], velocity: [f32; 3]) {
        let (p, r, v) = (position.as_ptr(), rotation.as_ptr(), velocity.as_ptr());
        unsafe { sys::mge_chase_camera_update(self.raw, dt, p, r, v) }
    }
    /// Behind the target at once.
    pub fn snap(&mut self, position: [f32; 3], rotation: [f32; 4]) {
        unsafe { sys::mge_chase_camera_snap(self.raw, position.as_ptr(), rotation.as_ptr()) }
    }
    /// Looks at the target from the front, to see what comes behind.
    pub fn set_look_back(&mut self, look_back: bool) {
        unsafe { sys::mge_chase_camera_set_look_back(self.raw, look_back) }
    }
    pub fn position(&self) -> [f32; 3] {
        let mut out = [0.0; 3];
        unsafe { sys::mge_chase_camera_position(self.raw, out.as_mut_ptr()) };
        out
    }
    /// Column-major view matrix.
    pub fn view(&self) -> [f32; 16] {
        let mut out = [0.0; 16];
        unsafe { sys::mge_chase_camera_view(self.raw, out.as_mut_ptr()) };
        out
    }
    /// Degrees, vertical.
    pub fn fov(&self) -> f32 {
        unsafe { sys::mge_chase_camera_fov(self.raw) }
    }
    /// Sets the app's view matrix, and a perspective with its field of view; optionally an entity's Transform.
    pub fn apply(&self, app: &mut App, entity: Option<Entity>) {
        let e = entity.unwrap_or(Entity::NULL).0;
        unsafe { sys::mge_chase_camera_apply(self.raw, app.raw, e) }
    }
}

impl Drop for ChaseCamera {
    fn drop(&mut self) {
        unsafe { sys::mge_chase_camera_destroy(self.raw) }
    }
}
