//! Forces, raycasts, vehicles and the chase camera (mirrors tests/c/test_c_vehicle.c).
use mge::physics::{self, BodyDesc, PhysicsWorld};
use mge::vehicle::{self, ChaseCamera, ChaseConfig, Drive, Input, VehicleDesc, Wheel};
use mge::{App, BlockDesc, BlockRegistry, Config, Entity, Game, Transform, VoxelWorld};
use std::cell::Cell;
use std::rc::Rc;

const DT: f32 = 1.0 / 60.0;

fn spawn(app: &mut App, body: &BodyDesc, position: [f32; 3]) -> Entity {
    let e = app.create_entity();
    let transform = Transform {
        position,
        ..Default::default()
    };
    app.set_transform(e, &transform).unwrap();
    physics::set_body(app, e, body).unwrap();
    e
}

fn forces_and_rays(app: &mut App, world: &mut PhysicsWorld, voxels: &mut VoxelWorld) {
    let cube = BodyDesc::cuboid([0.5; 3], 2.0);
    let held = spawn(app, &cube, [20.0, 10.0, 0.0]);
    let spun = spawn(app, &cube, [30.0, 10.0, 0.0]);
    let up = [0.0, 56.0, 0.0];
    for i in 0..30 {
        physics::add_force(app, held, up, None).unwrap();
        if i < 5 {
            physics::add_force(app, spun, up, Some([31.0, 10.0, 0.0])).unwrap();
        }
        world.step(app, Some(voxels), DT).unwrap();
    }
    assert!((app.transform(held).unwrap().position[1] - 10.0).abs() < 0.01);
    assert!(physics::body(app, spun).unwrap().angular_velocity[2] > 1.0);
    assert!(physics::add_force(app, Entity::NULL, up, None).is_err());

    let (above, down) = ([20.0, 15.0, 0.0], [0.0, -2.0, 0.0]);
    let hit = world
        .raycast(app, Some(&mut *voxels), above, down, 50.0, None)
        .unwrap();
    assert_eq!(hit.entity, Some(held));
    assert!((hit.distance - 4.5).abs() < 0.02 && hit.normal[1] > 0.99);
    let hit = world
        .raycast(app, Some(voxels), above, down, 50.0, Some(held))
        .unwrap();
    assert_eq!(hit.entity, None);
    assert!((hit.distance - 15.0).abs() < 1e-3 && hit.point[1].abs() < 1e-3);
    assert!(world
        .raycast(app, None, above, down, 50.0, Some(held))
        .is_none());
}

fn car(app: &mut App, world: &mut PhysicsWorld, voxels: &mut VoxelWorld) {
    let wheels = vehicle::car_wheels(1.6, 2.6, -0.1, 0.35, Drive::Front);
    assert!(wheels[0].driven && !wheels[2].driven && wheels[2].handbrake);
    assert_eq!(wheels[0].attach, [-0.8, -0.1, -1.3]);
    assert!(Wheel::default().grip > 1.0);
    let desc = VehicleDesc {
        top_speed: 20.0,
        ..Default::default()
    };
    assert!(desc.anti_lock && desc.acceleration > 0.0);

    let body = BodyDesc::cuboid([0.9, 0.35, 2.0], 1200.0);
    let car = spawn(app, &body, [0.0, 0.8, 0.0]);
    assert!(vehicle::set_desc(app, car, &desc).is_err() && !vehicle::has_vehicle(app, car));
    assert!(vehicle::state(app, car).is_none());
    vehicle::set_vehicle(app, car, &desc, &wheels).unwrap();
    let full = Input {
        throttle: 1.0,
        ..Default::default()
    };
    vehicle::set_input(app, car, full).unwrap();
    for _ in 0..300 {
        world.step(app, Some(&mut *voxels), DT).unwrap();
    }
    let state = vehicle::state(app, car).unwrap();
    assert!(state.speed > 17.0 && state.speed < 20.5);
    assert_eq!((state.wheel_count, state.grounded_wheels), (4, 4));
    let wheel = vehicle::wheel(app, car, 1).unwrap();
    assert!(wheel.grounded && wheel.ground.is_none() && wheel.contact_normal[1] > 0.99);
    assert!((wheel.position[1] - 0.35).abs() < 0.03 && wheel.load > 1000.0);
    assert!((wheel.spin * 0.35 - state.speed).abs() < 1.0);
    assert!(vehicle::wheel(app, car, 4).is_none());

    // Other settings keep the wheels as they are, and on ice it can hardly brake
    let desc = VehicleDesc {
        max_steer: 0.5,
        ..desc
    };
    vehicle::set_desc(app, car, &desc).unwrap();
    assert_eq!(vehicle::state(app, car).unwrap().grounded_wheels, 4);
    vehicle::set_grip(app, car, None, 0.05).unwrap();
    let stop = Input {
        brake: 1.0,
        steer: 1.0,
        ..Default::default()
    };
    vehicle::set_input(app, car, stop).unwrap();
    for _ in 0..60 {
        world.step(app, Some(&mut *voxels), DT).unwrap();
    }
    assert!(vehicle::state(app, car).unwrap().speed > 15.0);
    for wheel in 0..4 {
        vehicle::set_grip(app, car, Some(wheel), 1.2).unwrap();
    }
    assert!(vehicle::set_grip(app, car, Some(4), 1.2).is_err());
    for _ in 0..120 {
        world.step(app, Some(&mut *voxels), DT).unwrap();
    }
    assert!(vehicle::state(app, car).unwrap().speed.abs() < 0.1);
    vehicle::remove_vehicle(app, car);
    assert!(!vehicle::has_vehicle(app, car));
}

fn camera(app: &mut App) {
    let mut camera = ChaseCamera::new(&ChaseConfig {
        distance: 8.0,
        ..Default::default()
    });
    let (position, ahead) = ([1.0, 0.0, 2.0], [0.0, 0.0, 0.0, 1.0]);
    camera.snap(position, ahead);
    assert!((camera.position()[2] - 10.0).abs() < 1e-3 && (camera.fov() - 60.0).abs() < 1e-3);
    for _ in 0..300 {
        camera.update(DT, position, ahead, [0.0, 0.0, -40.0]);
    }
    assert!((camera.fov() - 72.0).abs() < 0.1);
    assert!((camera.view()[15] - 1.0).abs() < 1e-3);
    let eyes = app.create_entity();
    camera.apply(app, Some(eyes));
    assert_eq!(app.transform(eyes).unwrap().position, camera.position());
    camera.set_look_back(true);
    camera.snap(position, ahead);
    assert!(camera.position()[2] < 0.0);
}

struct Driving(Rc<Cell<bool>>);

impl Game for Driving {
    fn init(&mut self, app: &mut App) -> bool {
        let mut blocks = BlockRegistry::new();
        let stone = blocks.register(&BlockDesc {
            name: "stone".into(),
            solid: true,
            opaque: true,
            color: [1.0; 4],
        });
        let mut voxels =
            VoxelWorld::new(&blocks, Some(move |_, y, _| if y < 0 { stone } else { 0 }));
        let mut world = PhysicsWorld::new(None);
        forces_and_rays(app, &mut world, &mut voxels);
        car(app, &mut world, &mut voxels);
        camera(app);
        self.0.set(true);
        app.request_stop();
        true
    }
}

#[test]
fn forces_rays_a_car_and_its_camera() {
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Driving(done.clone()));
    assert!(done.get());
}
