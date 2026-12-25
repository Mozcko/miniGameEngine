//! Floating origin and cell streaming (mirrors tests/c/test_c_worlds.c).
use mge::worlds::{CellStreamer, FloatingOrigin, PartitionSettings};
use mge::{App, Config, Game};
use std::cell::Cell;
use std::rc::Rc;

#[test]
fn the_floating_origin_rebases_and_converts() {
    assert!(FloatingOrigin::new(0.0, 1.0).is_none());
    let origin = FloatingOrigin::new(100.0, 10.0).unwrap();
    assert!(origin.update(None, [50.0, 0.0, 0.0]).is_none());
    let shift = origin.update(None, [1234.0, 0.0, -567.0]).unwrap();
    assert_eq!(origin.rebase_count(), 1);
    let o = origin.origin();
    assert!((o[0] - 1230.0).abs() < 1e-9 && (o[2] + 570.0).abs() < 1e-9);
    assert!((shift[0] - 1230.0).abs() < 1e-3);
    let world = [1e7 + 0.25, 2.0, -3.5];
    let back = origin.to_world(origin.to_local(world));
    assert!((back[1] - 2.0).abs() < 1e-6 && (back[2] + 3.5).abs() < 1e-6);
}

struct Cells {
    result: Rc<Cell<i32>>,
}

impl Game for Cells {
    fn init(&mut self, app: &mut App) -> bool {
        let origin = FloatingOrigin::new(1000.0, 10.0).unwrap();
        let defaults = PartitionSettings::default();
        assert_eq!(defaults.cell_size, 256.0);
        let settings = PartitionSettings {
            cell_size: 10.0,
            load_radius: 15.0,
            unload_radius: 25.0,
            max_loads_per_update: 100,
            ..defaults
        };
        let loads = Rc::new(Cell::new(0));
        let counter = loads.clone();
        // Cells along +x hold one crate each (cell 2 is empty, cell 3 is broken JSON)
        let streamer = CellStreamer::new(app, &origin, &settings, move |x, _, _| {
            counter.set(counter.get() + 1);
            match x {
                2 => None,
                3 => Some("{ not json".into()),
                _ => Some(
                    r#"{"format":"mge-scene","entities":[{"id":1,"components":{"Transform":{"position":[5,0,5]}}}]}"#
                        .into(),
                ),
            }
        })
        .unwrap();

        let focus = [5.0, 0.0, 5.0];
        streamer.update(focus);
        assert_eq!(streamer.resident_count(), 0); // Loaded, shown on the next update
        assert!(loads.get() > 0);
        streamer.update(focus);
        assert!(streamer.resident_count() > 0);
        assert_eq!(streamer.cell_entities(0, 0, 0), Some(1));
        assert!(streamer.entity_count() > 0);
        assert_eq!(streamer.cell_entities(50, 0, 50), None);

        let away = [505.0, 0.0, 505.0];
        streamer.update(away);
        assert_eq!(streamer.cell_entities(0, 0, 0), None);
        streamer.flush(away);
        assert_eq!(streamer.cell_entities(50, 0, 50), Some(1));
        self.result.set(0);
        true
    }
    fn update(&mut self, app: &mut App, _dt: f32) {
        app.request_stop();
    }
}

#[test]
fn cells_stream_around_the_focus() {
    let result = Rc::new(Cell::new(1));
    let game = Cells {
        result: result.clone(),
    };
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert_eq!(result.get(), 0);
}
