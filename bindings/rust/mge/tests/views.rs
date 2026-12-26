//! Split screen, minimaps and mirrors (mirrors tests/c/test_c_views.c).
use mge::views::View;
use mge::{App, Config, Game, Texture};
use std::cell::Cell;
use std::rc::Rc;

struct Views {
    done: Rc<Cell<bool>>,
}

impl Game for Views {
    fn init(&mut self, app: &mut App) -> bool {
        let mut view = View::default();
        assert!(view.target.is_none() && view.rect == [0.0, 0.0, 1.0, 1.0]);
        assert!(view.layers == u32::MAX && view.sky && view.shadows && !view.mirrored);
        assert_eq!(View::split(2, 1, false).rect, [0.5, 0.0, 0.5, 1.0]);
        assert_eq!(View::split(2, 1, true).rect, [0.0, 0.5, 1.0, 0.5]);
        let (whole, half) = (view.size(app), View::split(2, 0, false).size(app));
        assert_eq!(whole, (half.0 * 2, half.1));

        let (center, right, up) = ([0.0, 1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]);
        assert!(!view.set_mirror([0.0, 1.0, -3.0], center, right, up, 100.0) && !view.mirrored);
        assert!(view.set_mirror([0.4, 1.5, 3.0], center, right, up, 100.0) && view.mirrored);
        assert!((view.view[0] + 1.0).abs() < 1e-4 && (view.view[13] + 1.5).abs() < 1e-4);

        let camera = app.create_entity();
        assert!(view.set_entity(app, camera).is_err());
        assert!(Texture::render(app, 32, 32, false).is_none()); // Headless
        assert!(app.add_view(&view).is_ok());
        app.set_draw_layers(3);
        self.done.set(true);
        app.request_stop();
        true
    }
}

#[test]
fn views() {
    let done = Rc::new(Cell::new(false));
    let game = Views { done: done.clone() };
    assert_eq!(mge::run(&Config::headless(1), game), 0);
    assert!(done.get());
}
