//! Fog of war, selection and group orders (mirrors tests/c/test_c_strategy.c).
use mge::strategy::*;
use mge::{App, Config, Entity, Game, Transform};
use std::cell::Cell;
use std::rc::Rc;

const MAPPING: GridMapping = GridMapping {
    origin: [-4.0, -4.0],
    cell_size: 0.5,
};

struct Outpost {
    units: Vec<Entity>,
    orders: Option<GroupOrders>,
    fog: FogOfWar,
    step: i32,
    done: Rc<Cell<bool>>,
}

fn fog() {
    assert!(FogOfWar::new(0, 1).is_err());
    let mut fog = FogOfWar::new(6, 1).unwrap();
    fog.set_height((2, 0), f32::INFINITY);
    let scout = FogViewer {
        radius: 3.0,
        ..Default::default()
    };
    assert!(fog.look(1, (0, 0), scout));
    assert!(!fog.look(1, (0, 0), FogViewer { team: 8, ..scout }));
    assert_eq!(fog.state((2, 0), 0), FogState::Visible);
    assert_eq!(fog.state((3, 0), 0), FogState::Hidden);
    let flier = FogViewer {
        radius: 9.0,
        team: 1,
        eye_height: f32::INFINITY,
    };
    assert!(fog.look(2, (0, 0), flier));
    fog.share_sight(1, 0, true);
    assert_eq!(fog.state((5, 0), 0), FogState::Visible);
    fog.share_sight(1, 0, false);
    assert!(fog.pixels(0).is_empty() && fog.update_picture(0, 0.0));
    assert_eq!(
        (fog.pixels(0).len(), fog.pixels(0)[3], fog.pixels(0)[23]),
        (24, 0, 255)
    );
    assert!(!fog.update_picture(0, 0.0));
    fog.forget(1);
    assert_eq!(fog.state((0, 0), 0), FogState::Explored);
    let saved = fog.save();
    let mut other = FogOfWar::new(6, 1).unwrap();
    assert!(!other.load("{}") && other.load(&saved));
    assert_eq!(other.state((3, 0), 0), FogState::Hidden);
    other.explore((3, 0), 0);
    assert_eq!(other.state((3, 0), 0), FogState::Explored);
    other.explore_all(0);
    assert_eq!(other.state((5, 0), 0), FogState::Explored);
}

fn selection(app: &mut App, units: &[Entity]) {
    // From above: 100 pixels for a unit, x to the right and z down
    let mut matrix = [0.0; 16];
    (matrix[0], matrix[6], matrix[9], matrix[14], matrix[15]) = (0.25, -0.01, -0.25, 0.5, 1.0);
    let mut identity = [0.0; 16];
    for i in 0..4 {
        identity[i * 5] = 1.0;
    }
    app.set_camera(&identity, &matrix);
    let mut view = ScreenView::of(app);
    assert_eq!(view.view_projection, matrix);
    (view.width, view.height) = (800.0, 800.0);
    let (point, radius) = view.project([1.0, 0.0, -2.0], 0.5).unwrap();
    assert!((point[0] - 500.0).abs() < 0.1 && (point[1] - 200.0).abs() < 0.1);
    assert!((radius - 50.0).abs() < 0.1);
    let place = view.ground(point, 0.0).unwrap();
    assert!((place[0] - 1.0).abs() < 0.01 && (place[2] + 2.0).abs() < 0.01);

    for (i, unit) in units.iter().enumerate() {
        let it = Selectable {
            radius: 0.4,
            team: i32::from(i == 3),
            kind: i as i32 % 2,
            ..Default::default()
        };
        set_selectable(app, *unit, Some(it)).unwrap();
    }
    let (first, second, nothing) = ([150.0, 150.0], [250.0, 150.0], [700.0, 700.0]);
    let mut chosen = Selection::new(0);
    assert_eq!(chosen.click(app, &view, first, SelectMode::Replace), 1);
    assert!(selectable(app, units[0]).unwrap().selected);
    assert_eq!(chosen.click(app, &view, second, SelectMode::Add), 2);
    assert_eq!(chosen.entities(app), units[..2]);
    chosen.store(app, 4);
    assert_eq!(chosen.click(app, &view, second, SelectMode::Toggle), 1);
    assert_eq!(chosen.recall(app, 5, SelectMode::Replace), 0);
    assert_eq!(chosen.recall(app, 4, SelectMode::Replace), 2);
    assert_eq!(chosen.kind_at(app, &view, first, SelectMode::Replace), 2);
    assert_eq!(chosen.entities(app), [units[0], units[2]]);
    assert_eq!(
        chosen.select_box(app, &view, [300.0; 2], [100.0; 2], SelectMode::Replace),
        2
    );
    assert_eq!(chosen.select(app, units, SelectMode::Replace), 3);
    assert_eq!(chosen.select(app, &[], SelectMode::Replace), 0);
    assert_eq!(view.entity_at(app, first, 4.0), Some(units[0]));
    assert_eq!(view.entity_at(app, nothing, 4.0), None);
    set_selectable(app, units[0], None).unwrap();
    assert_eq!(selectable(app, units[0]), None);
}

impl Game for Outpost {
    fn init(&mut self, app: &mut App) -> bool {
        for i in 0..4 {
            let unit = app.create_entity();
            let transform = Transform {
                position: [-2.5 + i as f32, 0.0, -2.5],
                ..Default::default()
            };
            app.set_transform(unit, &transform).unwrap();
            assert_eq!(nav_agent(app, unit), None);
            let agent = NavAgent {
                max_speed: 4.0,
                ..Default::default()
            };
            set_nav_agent(app, unit, Some(agent)).unwrap();
            self.units.push(unit);
        }
        fog();
        selection(app, &self.units);

        assert_eq!(
            formation_offsets(Formation::Wedge, 3, 2.0),
            [[0.0, 1.0], [-1.0, -1.0], [1.0, -1.0]]
        );
        assert!(GroupOrders::new(16, 16, &[1.0], MAPPING).is_err());
        let mut orders = GroupOrders::new(16, 16, &[1.0; 256], MAPPING).unwrap();
        for x in 0..14 {
            orders.set_cost((x, 6), 0.0); // A wall, open to the right
        }
        let target = [2.5, 0.0, 0.5];
        let mut options = MoveOptions {
            formation: Formation::Line,
            facing: Some([0.0, 1.0]),
            ..Default::default()
        };
        assert_eq!(orders.move_to(app, &self.units, target, &options), 4);
        assert_eq!(unit_place(app, self.units[0]).unwrap()[1], 0.5);
        options.queue = true;
        assert_eq!(orders.move_to(app, &self.units[3..], target, &options), 1);
        assert_eq!(unit_moves(app, self.units[3]), 2);
        orders.stop(app, &self.units[3..]);
        assert_eq!(unit_place(app, self.units[3]), None);
        assert!(hold_unit(app, self.units[2], true) && !hold_unit(app, Entity::NULL, true));
        self.orders = Some(orders);
        let eyes = FogViewer {
            radius: 4.0,
            team: 2,
            eye_height: 0.0,
        };
        set_fog_viewer(app, self.units[0], Some(eyes)).unwrap();
        true
    }

    fn fixed_update(&mut self, app: &mut App, dt: f32) {
        self.orders.as_mut().unwrap().step(app, dt);
        self.fog.update(app, MAPPING);
        self.step += 1;
        if self.step == 1 {
            assert_eq!(self.fog.state((3, 3), 2), FogState::Visible);
        }
        if self.step < 400 {
            return;
        }
        let z: Vec<f32> = self
            .units
            .iter()
            .map(|u| app.transform(*u).unwrap().position[2])
            .collect();
        assert!((z[0] - 0.5).abs() < 0.1 && (z[1] - 0.5).abs() < 0.1);
        assert!(z[2] < -2.0 && z[3] < -2.0);
        assert_eq!(unit_moves(app, self.units[2]), 1);
        assert_eq!(self.fog.state((3, 3), 2), FogState::Explored);
        self.done.set(true);
        app.request_stop();
    }
}

#[test]
fn a_small_outpost() {
    let done = Rc::new(Cell::new(false));
    let game = Outpost {
        units: Vec::new(),
        orders: None,
        fog: FogOfWar::new(16, 16).unwrap(),
        step: 0,
        done: done.clone(),
    };
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert!(done.get());
}
