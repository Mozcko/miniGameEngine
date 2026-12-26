//! Terrain (mirrors tests/c/test_c_terrain.c).
use mge::physics::{self, BodyDesc, PhysicsWorld};
use mge::terrain::{Layer, Noise, Rule, Settings, Terrain};
use mge::{App, Config, Game, Transform};
use std::cell::Cell;
use std::rc::Rc;

fn heights(app: &mut App) {
    let mut t = Terrain::new(Some(app), (33, 33), 1.0, [-16.0, 5.0, -16.0]).unwrap();
    assert!(Terrain::new(None, (1, 33), 1.0, [0.0; 3]).is_err());
    assert!(Terrain::from_png(None, "no/such/file.png", (0.0, 1.0), 1.0, [0.0; 3]).is_err());
    assert_eq!(t.size(), (33, 33));
    t.raise(0.0, 0.0, 6.0, 3.0);
    assert!(t.height_at(0.0, 0.0) == 8.0 && t.height_at(9.0, 0.0) == 5.0);
    let hit = t
        .raycast([0.5, 50.0, 0.5], [0.0, -2.0, 0.0], 100.0)
        .unwrap();
    assert!(hit.point[1] > 7.0 && hit.point[1] < 8.0 && hit.normal[1] > 0.5);
    assert!(t
        .raycast([0.5, 50.0, 0.5], [0.0, -2.0, 0.0], 10.0)
        .is_none());
    assert!(t.normal_at(3.0, 0.0)[0] > 0.1);
    t.smooth_all(2);
    t.smooth(0.0, 0.0, 3.0, 0.5);
    assert!(t.height_at(0.0, 0.0) < 8.0);
    t.flatten(0.0, 0.0, 8.0, 6.0, 1.0);
    assert_eq!(t.heights()[16 * 33 + 16], 1.0);

    let slope: Vec<f32> = (0..33 * 33).map(|i| (i % 33) as f32).collect();
    t.set_heights(&slope).unwrap();
    assert!(t.set_heights(&slope[1..]).is_err());
    let noise = Noise {
        height: 4.0,
        size: 20.0,
        bend: 3.0,
        ..Default::default()
    };
    t.add_noise(&noise).unwrap();
    let height = t.height_at(-6.0, 2.0);
    assert!(height != 15.0 && (height - 15.0).abs() <= 4.0);
    assert!(t
        .add_noise(&Noise {
            octaves: 0,
            ..noise
        })
        .is_err());
    t.set_origin([0.0; 3]);
    assert_eq!(t.height_at(2.0, 1.0), t.heights()[33 + 2]);
}

fn layers(app: &mut App) {
    let mut t = Terrain::new(Some(app), (65, 65), 1.0, [0.0; 3]).unwrap();
    t.raise(32.0, 32.0, 20.0, 30.0);
    let steep = Rule {
        min_slope: 35.0,
        ..Rule::new(1)
    };
    let top = Rule {
        min_height: 26.0,
        ..Rule::new(2)
    };
    t.apply_rules(&[steep, top]).unwrap();
    assert!(t.apply_rules(&[Rule::new(8)]).is_err());
    t.paint(2.0, 2.0, 4.0, 5, 1.0);
    let found =
        [(60.0, 2.0), (22.0, 32.0), (32.0, 32.0), (2.0, 2.0)].map(|(x, z)| t.layer_at(x, z));
    assert_eq!(found, [0, 1, 2, 5]);
    t.set_settings(&Settings {
        pbr: true,
        ..Default::default()
    })
    .unwrap();
    t.set_layer(0, &Layer::default()).unwrap();
    assert!(t.set_layer(8, &Layer::default()).is_err());
    t.draw(app); // Nothing without a GPU
}

fn standing(app: &mut App) {
    let mut t = Terrain::new(None, (65, 65), 1.0, [0.0; 3]).unwrap();
    t.raise(32.0, 32.0, 20.0, 6.0);
    let (mut feet, mut grounded) = ([8.0, 0.0, 32.0], false);
    for _ in 0..480 {
        let step = t
            .move_capsule(feet, (0.3, 1.8), [0.1, -0.05, 0.0], 45.0, grounded)
            .unwrap();
        (feet, grounded) = (step.feet, step.grounded);
    }
    assert!(grounded && feet[0] > 50.0);

    let ground = app.create_entity();
    app.set_transform(ground, &Transform::default()).unwrap();
    t.set_body(app, ground).unwrap();
    let ball = app.create_entity();
    let above = Transform {
        position: [32.0, 8.0, 32.0],
        ..Default::default()
    };
    app.set_transform(ball, &above).unwrap();
    physics::set_body(app, ball, &BodyDesc::cuboid([0.5; 3], 1.0)).unwrap();
    let mut world = PhysicsWorld::new(None);
    for _ in 0..120 {
        world.step(app, None, 1.0 / 60.0).unwrap();
    }
    assert!((app.transform(ball).unwrap().position[1] - 6.5).abs() < 0.1);
}

struct Ground(Rc<Cell<bool>>);

impl Game for Ground {
    fn init(&mut self, app: &mut App) -> bool {
        heights(app);
        layers(app);
        standing(app);
        self.0.set(true);
        app.request_stop();
        true
    }
}

#[test]
fn heights_layers_and_standing_on_it() {
    let done = Rc::new(Cell::new(false));
    mge::run(&Config::headless(1), Ground(done.clone()));
    assert!(done.get());
}
