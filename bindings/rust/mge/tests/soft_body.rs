//! Ropes and cloths (mirrors tests/c/test_c_soft_body.c).
use mge::physics::PhysicsWorld;
use mge::soft_body::{self, Sheet, SoftBodyDesc, SoftBodyState, SoftMeshOptions};
use mge::{App, Config, Game, Mesh, Transform};
use std::cell::Cell;
use std::rc::Rc;

const DT: f32 = 1.0 / 60.0;

fn at(position: [f32; 3]) -> Transform {
    Transform {
        position,
        ..Default::default()
    }
}

fn rope(app: &mut App, world: &mut PhysicsWorld) {
    let hook = app.create_entity();
    app.set_transform(hook, &at([2.0, 5.0, 0.0])).unwrap();
    let rope = app.create_entity();
    let (from, to) = ([0.0, 5.0, 0.0], [2.0, 5.0, 0.0]);
    let desc = SoftBodyDesc::default();
    assert!(desc.can_sleep && desc.friction > 0.0);
    soft_body::set_rope(app, rope, from, to, 21, 3.0, &desc).unwrap();
    assert!(soft_body::has_soft_body(app, rope) && !soft_body::has_soft_body(app, hook));
    soft_body::pin(app, rope, 0, None).unwrap();
    soft_body::pin(app, rope, 20, Some(hook)).unwrap();
    assert!(soft_body::pin(app, rope, 21, None).is_err());
    assert!(soft_body::pin(app, rope, 1, Some(rope)).is_err()); // It has no Transform

    app.set_transform(hook, &at([2.0, 7.0, 0.0])).unwrap();
    for _ in 0..120 {
        world.step(app, None, DT).unwrap();
    }
    let points = soft_body::positions(app, rope);
    assert_eq!(points.len(), 21);
    assert!((points[0][1] - 5.0).abs() < 1e-3 && (points[20][1] - 7.0).abs() < 1e-3);
    assert!(points[10][1] < 5.9);
    let expected = SoftBodyState {
        columns: 21,
        rows: 1,
        pins: 2,
        sleeping: false,
    };
    assert_eq!(soft_body::state(app, rope), Some(expected));

    soft_body::unpin(app, rope, 20).unwrap();
    let floating = SoftBodyDesc {
        gravity_scale: 0.0,
        damping: 100.0,
        ..desc
    };
    soft_body::set_desc(app, rope, &floating).unwrap();
    soft_body::shift(app, rope, [0.0, 10.0, 0.0]).unwrap();
    soft_body::wake(app, rope).unwrap();
    for _ in 0..60 {
        world.step(app, None, DT).unwrap();
    }
    let points = soft_body::positions(app, rope);
    assert!((points[0][1] - 15.0).abs() < 1e-3 && points[8][1] > 14.0);

    assert!(soft_body::set_rope(app, rope, from, to, 1, 0.0, &desc).is_err());
    soft_body::remove_soft_body(app, rope);
    assert!(soft_body::state(app, rope).is_none() && soft_body::positions(app, rope).is_empty());
}

fn flag(app: &mut App, world: &mut PhysicsWorld) {
    let flag = app.create_entity();
    let sheet = Sheet {
        corner: [0.0, 3.0, 0.0],
        right: [0.0, 0.0, 1.0],
        down: [0.0, -1.0, 0.0],
        columns: 9,
        rows: 7,
    };
    soft_body::set_cloth(app, flag, &sheet, &SoftBodyDesc::default()).unwrap();
    soft_body::pin(app, flag, 0, None).unwrap();
    soft_body::pin(app, flag, 6 * 9, None).unwrap();
    world.set_wind([15.0, 0.0, 0.0]).unwrap();
    world.set_soft_substeps(10).unwrap();
    assert!(world.set_soft_substeps(0).is_err());
    for _ in 0..90 {
        world.step(app, None, DT).unwrap();
    }
    assert!(soft_body::positions(app, flag)[8][0] > 0.4);

    // Headless it isn't drawn, but it is made all the same
    let mesh = Mesh::dynamic(app).unwrap();
    let options = SoftMeshOptions {
        color: [1.0, 0.0, 0.0, 1.0],
        ..Default::default()
    };
    soft_body::update_mesh(app, flag, &mesh, 0.5, &options).unwrap();
    let cube = Mesh::cube(app, 1.0).unwrap();
    assert!(soft_body::update_mesh(app, flag, &cube, 0.5, &options).is_err());
}

struct Yard(Rc<Cell<bool>>);

impl Game for Yard {
    fn init(&mut self, app: &mut App) -> bool {
        let mut world = PhysicsWorld::new(None);
        rope(app, &mut world);
        flag(app, &mut world);
        self.0.set(true);
        app.request_stop();
        true
    }
}

#[test]
fn a_rope_a_flag_and_its_mesh() {
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Yard(done.clone()));
    assert!(done.get());
}
