//! Runtime components: iteration, reflected fields in scenes and systems.
use mge::{App, Config, Entity, FieldType, Game, SystemPhase};
use std::cell::Cell;
use std::mem::offset_of;
use std::rc::Rc;

#[derive(Debug, Clone, Copy, PartialEq)]
#[repr(C)]
struct Health {
    current: f32,
    max: f32,
}

#[derive(Debug, Clone, Copy, PartialEq)]
#[repr(C)]
struct Velocity {
    v: [f32; 3],
}

struct Ecs {
    systems: Rc<Cell<u32>>,
    frames: u32,
}

impl Game for Ecs {
    fn init(&mut self, app: &mut App) -> bool {
        let health = app.register_component::<Health>("Health").unwrap();
        let velocity = app.register_component::<Velocity>("Velocity").unwrap();
        app.add_component_field(
            health,
            "current",
            FieldType::F32,
            offset_of!(Health, current),
        )
        .unwrap();
        app.add_component_field(health, "max", FieldType::F32, offset_of!(Health, max))
            .unwrap();
        assert!(app
            .add_component_field(health, "too_far", FieldType::Vec4, 4)
            .is_err());

        let a = app.create_entity();
        let b = app.create_entity();
        app.add_component(
            a,
            health,
            Health {
                current: 5.0,
                max: 10.0,
            },
        )
        .unwrap();
        app.add_component(
            b,
            health,
            Health {
                current: 1.0,
                max: 3.0,
            },
        )
        .unwrap();
        app.add_component(b, velocity, Velocity { v: [1.0, 0.0, 0.0] })
            .unwrap();

        let mut seen = 0;
        app.each(health, |_, h| {
            h.current = h.max;
            seen += 1;
        });
        assert_eq!(seen, 2);
        assert_eq!(app.component(a, health).unwrap().current, 10.0);

        assert!(app.group2(health, health).is_err());
        app.group2(health, velocity).unwrap();
        let mut pairs = Vec::new();
        app.each2(health, velocity, |e, h, v| {
            v.v[1] = h.current;
            pairs.push(e);
        });
        assert_eq!(pairs, vec![b]);
        assert_eq!(app.component(b, velocity).unwrap().v, [1.0, 3.0, 0.0]);

        // Reflected fields round-trip through a scene file
        let path = std::env::temp_dir().join(format!("mge_rust_ecs_{}.json", std::process::id()));
        let path = path.to_str().unwrap();
        app.save_scene(path).unwrap();
        let text = std::fs::read_to_string(path).unwrap();
        assert!(text.contains("Health") && text.contains("\"max\""));
        let before = count(app, health);
        assert_eq!(app.load_scene(path).unwrap(), 2);
        assert_eq!(count(app, health), before + 2);
        let _ = std::fs::remove_file(path);

        let counter = self.systems.clone();
        app.add_system(SystemPhase::Update, "count", move |app, dt| {
            assert!(dt >= 0.0);
            counter.set(counter.get() + 1);
            app.each(health, |_, h| h.current -= 0.0);
        })
        .unwrap();
        true
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        self.frames += 1;
        if self.frames == 3 {
            app.request_stop();
        }
    }
}

fn count(app: &mut App, id: mge::ComponentId<Health>) -> usize {
    let mut n = 0;
    app.each(id, |_: Entity, _| n += 1);
    n
}

#[test]
fn runtime_components_iterate_save_and_run_systems() {
    let systems = Rc::new(Cell::new(0));
    let game = Ecs {
        systems: systems.clone(),
        frames: 0,
    };
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert!(systems.get() >= 2);
    assert_eq!(Rc::strong_count(&systems), 1); // The system closure died with the app
}
