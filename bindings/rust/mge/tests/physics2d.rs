//! 2D rigid bodies (mirrors tests/c/test_c_physics2d.c).
use mge::physics2d::{
    self, BodyDesc2D, JointDesc2D, JointType2D, PhysicsWorld2D, Shape2D, Tile2D, TriggerEvent2D,
};
use mge::{App, Config, Entity, Game, Transform};
use std::cell::Cell;
use std::rc::Rc;

const DT: f32 = 1.0 / 60.0;

fn spawn(app: &mut App, body: &BodyDesc2D, x: f32, y: f32) -> Entity {
    let e = app.create_entity();
    let transform = Transform {
        position: [x, y, 0.0],
        ..Default::default()
    };
    app.set_transform(e, &transform).unwrap();
    physics2d::set_body(app, e, body).unwrap();
    e
}

struct Bodies(Rc<Cell<bool>>);

impl Game for Bodies {
    fn init(&mut self, app: &mut App) -> bool {
        // 12 x 6 tiles: ground and a one-way platform
        let mut tiles = [Tile2D::Empty; 72];
        tiles[60..].fill(Tile2D::Solid);
        tiles[26] = Tile2D::OneWay;
        let mut world = PhysicsWorld2D::new(Some([0.0, 20.0]));
        world.set_tiles(&tiles, 12, [1.0, 1.0]).unwrap();
        assert!(world.set_substeps(0).is_err() && world.set_unit(0.0).is_err());
        world.set_substeps(6).unwrap();
        world.set_unit(1.0).unwrap();
        world.set_sleep(0.05, 0.25).unwrap();

        let corners = vec![[0.0, -0.6], [0.6, 0.3], [-0.6, 0.3]];
        let triangle = BodyDesc2D::new(Shape2D::Polygon(corners));
        let square = BodyDesc2D::new(Shape2D::Box {
            half_extents: [0.5; 2],
        });
        let sensor = BodyDesc2D {
            is_trigger: true,
            mass: 0.0,
            ..square.clone()
        };
        let on_platform = spawn(app, &triangle, 2.5, 1.0);
        let on_ground = spawn(app, &square, 6.0, 4.5);
        let trigger = spawn(app, &sensor, 2.5, 1.8);
        let mut events = Vec::new();
        for _ in 0..90 {
            world.step(app, DT).unwrap();
            events.extend(world.trigger_events());
        }
        let entered = TriggerEvent2D {
            trigger,
            other: on_platform,
            entered: true,
        };
        assert_eq!(events, [entered]);
        assert!((app.transform(on_platform).unwrap().position[1] - 1.7).abs() < 0.01);
        let body = physics2d::body(app, on_platform).unwrap();
        assert!(body.grounded && body.sleeping && world.sleeping_count() == 2);
        assert!(matches!(&body.shape, Shape2D::Polygon(corners) if corners.len() == 3));

        let down = [0.0, 1.0];
        let hit = world.raycast([6.0, 2.0], down, 10.0, !0).unwrap();
        assert!(hit.entity == Some(on_ground) && (hit.distance - 2.0).abs() < 0.01);
        let hit = world.raycast([8.0, 2.0], down, 10.0, !0).unwrap();
        assert!(hit.entity.is_none() && hit.normal == [0.0, -1.0]);
        assert!(world.raycast([8.0, 2.0], down, 1.0, !0).is_none());

        physics2d::apply_impulse(app, on_ground, [3.0, 0.0], Some([6.0, 4.0])).unwrap();
        let body = physics2d::body(app, on_ground).unwrap();
        assert!((body.angular_velocity - 9.0).abs() < 0.05);
        physics2d::set_velocity(app, on_ground, None, Some(0.0)).unwrap();
        let body = physics2d::body(app, on_ground).unwrap();
        assert!(body.angular_velocity == 0.0 && body.velocity[0] > 2.9);
        physics2d::wake(app, on_platform).unwrap();
        physics2d::remove_body(app, on_ground);
        assert!(physics2d::body(app, on_ground).is_none());

        let empty = app.create_entity();
        let many = BodyDesc2D::new(Shape2D::Polygon(vec![[0.0; 2]; 9]));
        assert!(physics2d::set_body(app, empty, &many).is_err());
        self.0.set(true);
        app.request_stop();
        true
    }
}

struct Joined(Rc<Cell<bool>>);

impl Game for Joined {
    fn init(&mut self, app: &mut App) -> bool {
        let mut world = PhysicsWorld2D::new(None);
        world.set_tiles(&[], 0, [1.0; 2]).unwrap();
        let ball = BodyDesc2D::new(Shape2D::Circle { radius: 0.2 });
        let bar = BodyDesc2D::new(Shape2D::Capsule {
            radius: 0.1,
            height: 1.0,
        });

        let hanging = spawn(app, &bar, 0.0, 2.0);
        let mut rod = JointDesc2D::new(JointType2D::Distance);
        assert!(rod.min_limit < 0.0);
        rod.anchor = [0.0, 2.0];
        world.add_joint(app, hanging, None, &rod).unwrap();

        let wheel = spawn(app, &ball, 5.0, 0.0);
        let mut axle = JointDesc2D::new(JointType2D::Revolute);
        axle.anchor = [5.0, 0.0];
        axle.motor = true;
        axle.motor_speed = 1.0;
        let axle = world.add_joint(app, wheel, None, &axle).unwrap();

        let load = spawn(app, &ball, 9.0, 0.0);
        let mut weld = JointDesc2D::new(JointType2D::Weld);
        weld.break_force = 5.0;
        let weak = world.add_joint(app, load, None, &weld).unwrap();
        let mut broken = Vec::new();
        for _ in 0..60 {
            world.step(app, DT).unwrap();
            broken.extend(world.broken_joints());
        }
        assert!(broken == [weak] && !world.joint_exists(weak));
        assert!((app.transform(hanging).unwrap().position[1] - 2.0).abs() < 0.01);
        assert!((world.joint_angle(axle) - 1.0).abs() < 0.02);
        world.set_motor(axle, false, 0.0).unwrap();
        assert!(world.set_motor(weak, true, 1.0).is_err());
        world.remove_joint(axle);
        assert!(!world.joint_exists(axle));
        assert!(world.add_joint(app, load, Some(load), &weld).is_none());
        self.0.set(true);
        app.request_stop();
        true
    }
}

#[test]
fn bodies_rest_on_tiles() {
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Bodies(done.clone()));
    assert!(done.get());
}

#[test]
fn joints_hold_turn_and_break() {
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Joined(done.clone()));
    assert!(done.get());
}
