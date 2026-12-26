//! Fonts, outlines and shadows of texts (mirrors tests/c/test_c_fonts.c)
use mge::fonts::{self, Font, TextEffects};
use mge::{App, Config, Game};
use std::cell::Cell;
use std::rc::Rc;

#[derive(Default)]
struct Menu {
    font: Option<Font>,
    done: Rc<Cell<bool>>,
}

impl Game for Menu {
    fn update(&mut self, app: &mut App, _dt: f32) {
        assert_eq!(fonts::measure_builtin("abc", 16.0), (48.0, 20.0));
        assert!(Font::load(app, "fonts/missing.json", 0.0).is_err());
        assert!(Font::load(app, "fonts/missing.ttf", 20.0).is_err());
        let font = Font::load(app, "fonts/inter.json", 0.0).unwrap();
        let (width, height) = font.measure("Hello", 20.0);
        assert!(width > 40.0 && width < 60.0 && height > 20.0);
        let apart = font.measure("A", 100.0).0 + font.measure("V", 100.0).0;
        assert!(font.measure("AV", 100.0).0 < apart - 3.0); // Kerning

        let effects = TextEffects {
            outline: 2.0,
            ..Default::default()
        };
        assert_eq!(effects.outline_color, [0.0, 0.0, 0.0, 1.0]);
        fonts::set_ui_text_effects(app, &effects).unwrap();
        fonts::set_ui_font(app, Some(&font), 20.0).unwrap();
        app.ui_begin(800.0, 600.0);
        app.ui_label("Hello");
        assert!(fonts::set_ui_font(app, None, 16.0).is_err());
        app.ui_end();
        self.font = Some(font);
        self.done.set(true);
        app.request_stop();
    }
}

#[test]
fn fonts_measure_and_style_the_ui() {
    let game = Menu::default();
    let done = game.done.clone();
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert!(done.get());
}
