//! Headless tests of the safe API (no window, GPU or audio device).
use mge::{App, Config, Entity, Game, Transform};
use std::sync::Mutex;

// The engine is main-thread only and keeps per-process state: one app at a time
static ONE_APP: Mutex<()> = Mutex::new(());
fn serial() -> std::sync::MutexGuard<'static, ()> {
    ONE_APP.lock().unwrap_or_else(|e| e.into_inner())
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
struct Velocity {
    x: f32,
    y: f32,
}

#[derive(Default)]
struct Sim {
    frames: u32,
    fixed_steps: u32,
    entity: Option<Entity>,
    velocity: Option<mge::ComponentId<Velocity>>,
    shut_down: bool,
}

impl Game for Sim {
    fn init(&mut self, app: &mut App) -> bool {
        let e = app.create_entity();
        assert!(app.is_valid(e));
        app.set_transform(
            e,
            &Transform {
                position: [1.0, 2.0, 3.0],
                ..Default::default()
            },
        )
        .unwrap();
        let velocity = app.register_component::<Velocity>("Velocity").unwrap();
        app.add_component(e, velocity, Velocity { x: 1.0, y: 0.5 })
            .unwrap();
        assert!(app.has_component(e, velocity));
        // Same name and layout: the same id
        assert!(app.register_component::<Velocity>("Velocity").is_ok());
        self.entity = Some(e);
        self.velocity = Some(velocity);
        true
    }

    fn fixed_update(&mut self, app: &mut App, dt: f32) {
        self.fixed_steps += 1;
        let (e, velocity) = (self.entity.unwrap(), self.velocity.unwrap());
        let v = app.component(e, velocity).unwrap();
        let mut t = app.transform(e).unwrap();
        t.position[0] += v.x * dt;
        t.position[1] += v.y * dt;
        app.set_transform(e, &t).unwrap();
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        self.frames += 1;
        let (e, velocity) = (self.entity.unwrap(), self.velocity.unwrap());
        assert!(app.update_component(e, velocity, |v| v.x += 1.0));
    }

    fn shutdown(&mut self, _app: &mut App) {
        self.shut_down = true;
    }
}

#[test]
fn runs_headless_with_entities_components_and_callbacks() {
    let _one = serial();
    struct Probe(Sim);
    impl Game for Probe {
        fn init(&mut self, app: &mut App) -> bool {
            self.0.init(app)
        }
        fn fixed_update(&mut self, app: &mut App, dt: f32) {
            self.0.fixed_update(app, dt)
        }
        fn update(&mut self, app: &mut App, dt: f32) {
            self.0.update(app, dt)
        }
        fn shutdown(&mut self, app: &mut App) {
            self.0.shutdown(app);
            let e = self.0.entity.unwrap();
            assert_eq!(self.0.frames, 30);
            // 30 updates added 1 each (fixed steps depend on real time: not counted here)
            assert_eq!(app.component(e, self.0.velocity.unwrap()).unwrap().x, 31.0);
            assert!(app.transform(e).unwrap().position[2] == 3.0);
        }
    }
    assert_eq!(mge::run(&Config::headless(30), Probe(Sim::default())), 0);
}

#[test]
fn errors_come_back_as_results() {
    let _one = serial();
    struct Errors;
    impl Game for Errors {
        fn init(&mut self, app: &mut App) -> bool {
            let missing = Entity(12345);
            assert!(!app.is_valid(missing));
            assert!(app.set_transform(missing, &Transform::default()).is_err());
            let err = app.register_component::<[u8; 4]>("").unwrap_err();
            assert!(!err.message.is_empty());
            assert!(app.load_scene("no/such/scene.json").is_err());
            true
        }
    }
    assert_eq!(mge::run(&Config::headless(2), Errors), 0);
}

#[test]
fn scenes_round_trip_through_files() {
    let _one = serial();
    let path = std::env::temp_dir().join("mge_rust_scene_test.json");
    let path_text = path.to_string_lossy().into_owned();
    struct Save(String);
    impl Game for Save {
        fn init(&mut self, app: &mut App) -> bool {
            let e = app.create_entity();
            app.set_transform(
                e,
                &Transform {
                    position: [7.0, 8.0, 9.0],
                    ..Default::default()
                },
            )
            .unwrap();
            app.save_scene(&self.0).unwrap();
            true
        }
    }
    struct Load(String);
    impl Game for Load {
        fn init(&mut self, app: &mut App) -> bool {
            assert_eq!(app.load_scene(&self.0).unwrap(), 1);
            true
        }
    }
    assert_eq!(mge::run(&Config::headless(1), Save(path_text.clone())), 0);
    assert_eq!(mge::run(&Config::headless(1), Load(path_text)), 0);
    let _ = std::fs::remove_file(path);
}

#[test]
#[should_panic(expected = "a game callback panicked")]
fn a_panic_stops_the_app_cleanly_and_resumes_after() {
    let _one = serial();
    struct Boom;
    impl Game for Boom {
        fn update(&mut self, _app: &mut App, _dt: f32) {
            panic!("boom");
        }
    }
    mge::run(&Config::headless(10), Boom);
}

#[test]
fn gpu_resources_are_harmless_headless() {
    let _one = serial();
    struct NoGpu;
    impl Game for NoGpu {
        fn init(&mut self, app: &mut App) -> bool {
            // Without a GPU the handle (if any) is inert; creating and dropping it must be harmless
            drop(mge::Mesh::cube(app, 1.0));
            true
        }
    }
    assert_eq!(mge::run(&Config::headless(1), NoGpu), 0);
}
