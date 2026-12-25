//! Jolt worlds (mirrors tests/c/test_c_worlds.c); only the stubs without Jolt.
use mge::jolt::{self, BodyDesc, JointDesc, JointType, JoltWorld, Motion, Shape};
use mge::{App, Config, Game, Transform};
use std::cell::Cell;
use std::rc::Rc;

#[test]
fn bodies_fall_rays_hit_and_joints_break() {
    if !jolt::available() {
        assert!(JoltWorld::new(None).is_none());
        return;
    }
    let mut world = JoltWorld::new(None).unwrap();
    let ground = BodyDesc {
        motion: Motion::Static,
        half_extents: [20.0, 0.5, 20.0],
        ..Default::default()
    };
    assert!(world.add_body(&ground, [0.0, -0.5, 0.0], None).is_some());
    let ball = BodyDesc {
        shape: Shape::Sphere,
        radius: 0.5,
        ..Default::default()
    };
    let sphere = world.add_body(&ball, [0.0, 5.0, 0.0], None).unwrap();
    assert_eq!(world.body_count(), 2);
    for _ in 0..180 {
        world.step(1.0 / 60.0);
    }
    let (p, _) = world.transform(sphere).unwrap();
    assert!((p[1] - 0.5).abs() < 0.1); // Resting on the floor

    let hit = world
        .raycast([0.0, 10.0, 0.0], [0.0, -1.0, 0.0], 100.0)
        .unwrap();
    assert_eq!(hit.body, sphere);
    assert!((hit.point[1] - 1.0).abs() < 0.1);

    let hinge = JointDesc {
        anchor: [0.0, 0.5, 0.0],
        break_force: 1.0,
        ..JointDesc::new(JointType::Hinge)
    };
    let joint = world.add_joint(sphere, None, &hinge).unwrap();
    world.add_impulse(sphere, [0.0, 500.0, 0.0]).unwrap();
    for _ in 0..10 {
        world.step(1.0 / 60.0);
    }
    assert!(world.joint_broken(joint));
    world.set_velocity(sphere, [1.0, 0.0, 0.0]).unwrap();
    assert!(world.velocity(sphere).is_ok());

    world.remove_body(sphere);
    assert!(world.transform(sphere).is_err());
}

struct Falling {
    world: Option<JoltWorld>,
    entity: Option<mge::Entity>,
    fell: Rc<Cell<bool>>,
    steps: u32,
}

impl Game for Falling {
    fn init(&mut self, app: &mut App) -> bool {
        self.world = JoltWorld::new(None);
        let e = app.create_entity();
        let start = Transform {
            position: [0.0, 10.0, 0.0],
            ..Default::default()
        };
        app.set_transform(e, &start).unwrap();
        jolt::set_component(app, e, &BodyDesc::default()).unwrap();
        self.entity = Some(e);
        true
    }
    fn update(&mut self, app: &mut App, _dt: f32) {
        // A fixed 60 Hz step per frame keeps the test independent of the wall clock
        self.world.as_mut().unwrap().step_app(app, 1.0 / 60.0);
        self.steps += 1;
        let e = self.entity.unwrap();
        if self.steps == 30 {
            assert!(jolt::component_body(app, e).is_some());
            self.fell.set(app.transform(e).unwrap().position[1] < 10.0);
            app.request_stop();
        }
    }
}

#[test]
fn an_entity_body_moves_its_transform() {
    if !jolt::available() {
        return;
    }
    let fell = Rc::new(Cell::new(false));
    let game = Falling {
        world: None,
        entity: None,
        fell: fell.clone(),
        steps: 0,
    };
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert!(fell.get());
}
