//! Rigid bodies on the engine's own solver (mirrors tests/c/test_c_physics.c).
use mge::physics::{self, BodyDesc, CollisionMesh, JointDesc, JointType, PhysicsWorld, Shape};
use mge::{App, BlockDesc, BlockRegistry, Config, Entity, Game, Transform, VoxelWorld};
use std::cell::Cell;
use std::rc::Rc;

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

struct Bodies(Rc<Cell<bool>>);

impl Game for Bodies {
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

        let corners = [
            [10.0, 1.0, -9.0],
            [30.0, 1.0, -9.0],
            [30.0, 1.0, 9.0],
            [10.0, 1.0, 9.0],
        ];
        let mesh = CollisionMesh::new(&corners, &[0, 2, 1, 0, 3, 2]).unwrap();
        spawn(app, &BodyDesc::static_mesh(&mesh), [0.0; 3]);
        drop(mesh); // The body keeps the triangles

        let ball = BodyDesc {
            velocity: [3.0, 0.0, 0.0],
            ..BodyDesc::sphere(0.5, 1.0)
        };
        let rolling = spawn(app, &ball, [0.0, 0.5, 0.0]);
        let on_mesh = spawn(app, &ball, [15.0, 2.0, 0.0]);
        let domino = spawn(
            app,
            &BodyDesc::cuboid([0.1, 0.6, 0.5], 1.0),
            [0.0, 0.6, 5.0],
        );
        physics::apply_impulse(app, domino, [1.5, 0.0, 0.0], Some([0.0, 1.1, 5.0])).unwrap();

        let mut world = PhysicsWorld::new(None);
        assert!(world.set_substeps(0).is_err());
        world.set_substeps(6).unwrap();
        for _ in 0..90 {
            world.step(app, Some(&mut voxels), 1.0 / 60.0).unwrap();
        }

        let height = |app: &App, e| app.transform(e).unwrap().position[1];
        assert!((height(app, rolling) - 0.5).abs() < 0.02);
        assert!((height(app, on_mesh) - 1.5).abs() < 0.02);
        assert!((height(app, domino) - 0.1).abs() < 0.02);
        assert!(app.transform(domino).unwrap().rotation[2].abs() > 0.69);
        let body = physics::body(app, rolling).unwrap();
        assert_eq!(body.shape, Shape::Sphere);
        assert!(body.grounded && body.rotates && body.angular_velocity[2] < -3.0);

        physics::set_velocity(app, rolling, None, Some([0.0; 3])).unwrap();
        let body = physics::body(app, rolling).unwrap();
        assert!(body.velocity[0] > 1.0 && body.angular_velocity[2] == 0.0);

        let body = physics::body(app, domino).unwrap();
        assert!(body.can_sleep && body.sleeping && world.sleeping_count() >= 1);
        physics::wake(app, domino).unwrap();
        world.set_sleep(0.0, 0.5).unwrap();
        world.step(app, Some(&mut voxels), 1.0 / 60.0).unwrap();
        assert!(!physics::body(app, domino).unwrap().sleeping && world.sleeping_count() == 0);
        assert!(world.set_sleep(-1.0, 0.5).is_err());

        let empty = app.create_entity();
        assert!(physics::body(app, empty).is_none());
        assert!(physics::apply_impulse(app, empty, [1.0; 3], None).is_err());
        self.0.set(true);
        app.request_stop();
        true
    }
}

struct Joined(Rc<Cell<bool>>);

impl Game for Joined {
    fn init(&mut self, app: &mut App) -> bool {
        let mut world = PhysicsWorld::new(None);
        let door = spawn(app, &BodyDesc::cuboid([0.5; 3], 1.0), [1.0, 0.0, 0.0]);
        let mut desc = JointDesc::new(JointType::Hinge);
        assert!(desc.max_limit > 3.0 && desc.max_motor_force > 0.0);
        desc.axis = [0.0, 1.0, 0.0];
        desc.min_limit = 0.0;
        desc.max_limit = 1.5;
        let hinge = world.add_joint(app, door, None, &desc).unwrap();
        world.set_motor(hinge, true, 2.0).unwrap();

        let link = spawn(app, &BodyDesc::sphere(0.2, 1.0), [0.0, 20.0, 0.0]);
        let weight = spawn(app, &BodyDesc::sphere(0.2, 50.0), [0.0, 18.0, 0.0]);
        let mut desc = JointDesc::new(JointType::Fixed);
        world.add_joint(app, link, None, &desc).unwrap();
        desc.break_force = 500.0;
        let weld = world.add_joint(app, weight, Some(link), &desc).unwrap();
        let mut broken = Vec::new();
        for _ in 0..120 {
            world.step(app, None, 1.0 / 60.0).unwrap();
            broken.extend(world.broken_joints());
        }
        assert_eq!(broken, [weld]);
        assert!(!world.joint_exists(weld) && world.joint_exists(hinge));
        assert!((world.joint_position(hinge) - 1.5).abs() < 0.01);
        assert!((app.transform(link).unwrap().position[1] - 20.0).abs() < 0.01);
        assert!(world.set_motor(weld, true, 1.0).is_err());

        let mut desc = JointDesc::new(JointType::Cone);
        desc.collide_connected = true;
        let cone = world.add_joint(app, link, Some(door), &desc).unwrap();
        world.remove_joint(cone);
        assert!(!world.joint_exists(cone));
        world.shift_origin([100.0, 0.0, 0.0]);
        assert!(world.add_joint(app, link, Some(link), &desc).is_none());
        self.0.set(true);
        app.request_stop();
        true
    }
}

#[test]
fn joints_hold_turn_and_break() {
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Joined(done.clone()));
    assert!(done.get());
}

#[test]
fn bodies_roll_and_tip_over() {
    assert!(CollisionMesh::new(&[], &[]).is_none());
    assert_eq!(BodyDesc::capsule(0.3, 2.0, 4.0).height, 2.0);
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Bodies(done.clone()));
    assert!(done.get());
}
