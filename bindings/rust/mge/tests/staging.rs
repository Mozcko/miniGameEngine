//! Characters that go to their marks (mirrors tests/c/test_c_staging.c)
use mge::staging::{StagePose, StageSet, Walk};
use mge::{App, Config, Entity, Game, Model, NavMesh};

const SKINNED: &[u8] = include_bytes!("../../../testdata/skinned.gltf");
const DOOR: [f32; 3] = [3.0, 0.0, 0.0];
const BENCH: [f32; 3] = [0.0, 0.0, 3.0];

struct Scene {
    model: Option<Model>,
    ana: Entity,
    stage: StageSet,
    step: i32,
    elapsed: f32,
    done: std::rc::Rc<std::cell::Cell<bool>>,
}

fn is_at(app: &App, entity: Entity, x: f32, z: f32) -> bool {
    let at = app.transform(entity).unwrap().position;
    (at[0] - x).abs() < 1e-3 && (at[2] - z).abs() < 1e-3
}

impl Game for Scene {
    fn init(&mut self, app: &mut App) -> bool {
        let mut model = Model::load_memory(app, SKINNED).unwrap();
        self.ana = model.instantiate(app).unwrap();
        self.model = Some(model);
        let (stage, walk) = (&self.stage, Walk::default());

        let mut ana = app.actor(self.ana);
        assert!(ana.walk_to_mark(stage, "door", &walk).is_err()); // No staging yet
        assert!(ana.set_staging(Some("Jump"), None).is_err());
        assert!(ana.set_staging(None, Some("Nose")).is_err());
        ana.set_staging(Some("Idle"), None).unwrap();
        assert!(ana.walk_to_mark(stage, "door", &walk).is_err()); // How?
        assert!(ana.set_gait("walk", Some("Jump"), 0.0).is_err());
        ana.set_gait("walk", Some("Spin"), 20.0).unwrap();
        let mut sit = StagePose {
            looping: Some("Jump"),
            ..Default::default()
        };
        assert!(ana.set_staging_pose("sit", &sit).is_err());
        (sit.looping, sit.approach) = (Some("Idle"), 0.5);
        ana.set_staging_pose("sit", &sit).unwrap();
        assert!(ana.walk_to_mark(stage, "window", &walk).is_err());
        assert!(ana.place_at_mark(stage, "window").is_err());
        assert!(ana
            .walk_to(Some(stage), [90.0, 0.0, 0.0], None, &walk)
            .is_err()); // Outside of the floor
        assert!(ana.staging_seconds_left() == 0.0 && ana.staging_pose().is_none());
        true
    }
    fn update(&mut self, app: &mut App, dt: f32) {
        self.elapsed += dt;
        assert!(self.elapsed < 5.0, "stuck at {}", self.step);
        let mut ana = app.actor(self.ana);
        if ana.staging_seconds_left() > 0.0 {
            return;
        }
        self.step += 1;
        match self.step {
            1 => {
                let how = Walk {
                    seconds: 0.1,
                    ..Default::default()
                };
                ana.walk_to_mark(&self.stage, "door", &how).unwrap();
                assert!((ana.staging_seconds_left() - 0.1).abs() < 1e-4);
            }
            2 => {
                assert!(is_at(app, self.ana, 3.0, 0.0));
                let mut ana = app.actor(self.ana);
                ana.walk_to_mark(&self.stage, "bench", &Walk::default())
                    .unwrap();
                assert_eq!(ana.staging_pose().as_deref(), Some("sit"));
            }
            3 => {
                assert!(is_at(app, self.ana, 0.0, 3.0));
                let mut ana = app.actor(self.ana);
                ana.stand().unwrap();
                assert_eq!(ana.staging_pose(), None);
            }
            4 => {
                assert!(is_at(app, self.ana, -0.5, 3.0)); // In front of the bench
                let how = Walk {
                    short_of: 1.0,
                    seconds: 0.1,
                    ..Default::default()
                };
                let mut ana = app.actor(self.ana);
                ana.walk_to(None, DOOR, Some(180.0), &how).unwrap();
            }
            5 => {
                let at = app.transform(self.ana).unwrap().position;
                assert!(((at[0] - 3.0).hypot(at[2]) - 1.0).abs() < 1e-3);
                let mut ana = app.actor(self.ana);
                ana.turn_to(BENCH, 60.0).unwrap();
                assert!(ana.staging_seconds_left() > 50.0);
                ana.stop_staging();
                assert_eq!(ana.staging_seconds_left(), 0.0);
                ana.place_at_mark(&self.stage, "bench").unwrap();
                ana.finish_staging();
            }
            7 => {
                assert!(is_at(app, self.ana, 0.0, 3.0));
                self.done.set(true);
                app.request_stop();
            }
            _ => {}
        }
    }
}

#[test]
fn staging() {
    let corners = [
        [-9.0, 0.0, -9.0],
        [9.0, 0.0, -9.0],
        [-9.0, 0.0, 9.0],
        [9.0, 0.0, 9.0],
    ];
    let mut stage = StageSet::default();
    stage.set_mark("door", DOOR, 90.0, None).unwrap();
    stage.set_mark("bench", BENCH, -90.0, Some("sit")).unwrap();
    assert!(stage.set_mark("", BENCH, 0.0, None).is_err());
    stage.set_floor(None).unwrap();
    {
        let floor = NavMesh::build(&corners, &[0, 2, 1, 1, 2, 3], 0.0).unwrap();
        stage.set_floor(Some(&floor)).unwrap(); // It keeps a copy
    }
    let done = std::rc::Rc::new(std::cell::Cell::new(false));
    let scene = Scene {
        model: None,
        ana: Entity::NULL,
        stage,
        step: 0,
        elapsed: 0.0,
        done: done.clone(),
    };
    assert_eq!(mge::run(&Config::headless(0), scene), 0);
    assert!(done.get());
}
