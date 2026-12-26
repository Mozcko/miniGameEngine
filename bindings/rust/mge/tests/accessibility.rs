//! Colour vision, contrast and subtitles (mirrors tests/c/test_c_accessibility.c)
use mge::accessibility::{self as access, ColorDeficiency, ColorVision, SubtitleTrack};
use mge::{App, Config, Game};
use std::cell::Cell;
use std::rc::Rc;

const TRACK: &str =
    "1\n00:00:01,000 --> 00:00:02,000\nANA: Hello\n\n2\n00:00:03,000 --> 00:00:04,000\n[Thunder]\n";

#[derive(Default)]
struct Talk {
    frame: i32,
    done: Rc<Cell<bool>>,
}

impl Game for Talk {
    fn update(&mut self, app: &mut App, _dt: f32) {
        self.frame += 1;
        match self.frame {
            1 => {
                let vision = ColorVision {
                    deficiency: ColorDeficiency::Deutan,
                    simulate: false,
                    strength: 1.0,
                };
                access::set_color_vision(app, Some(vision)).unwrap();
                access::set_color_vision(app, None).unwrap();
                access::set_text_scale(app, 2.0);
                access::set_high_contrast(app, true);
                let mut settings = access::SubtitleSettings::default();
                assert!(settings.enabled && settings.lines == 2);
                settings.captions = false;
                access::set_subtitle_settings(app, &settings).unwrap();
                access::say(app, "Ana", "Hello", 60.0, 0.0);
                access::say(app, "", "Later", 0.0, 60.0);
                access::caption(app, "Door creaks", 0.0, 0.0);
            }
            2 => {
                let shown = access::subtitles(app);
                assert_eq!(shown.len(), 1); // Captions are off
                assert_eq!((&*shown[0].speaker, &*shown[0].text), ("Ana", "Hello"));
                access::set_speaker_color(app, "Ana", [1.0, 0.5, 0.0]);
            }
            _ => {
                access::clear_subtitles(app);
                assert!(access::subtitles(app).is_empty());
                access::follow(app, Some(&SubtitleTrack::parse(TRACK).unwrap()), 1.5);
                assert_eq!(access::subtitles(app)[0].text, "Hello"); // Also without the track
                access::follow(app, None, 0.0);
                assert!(access::subtitles(app).is_empty());
                self.done.set(true);
                app.request_stop();
            }
        }
    }

    fn render(&mut self, app: &mut App) {
        app.ui_begin(800.0, 600.0);
        access::draw_subtitles(app, 0.0);
        app.ui_end();
    }
}

#[test]
fn colours_and_subtitles() {
    assert!(access::contrast_ratio([1.0; 3], [0.0; 3]) > 20.9);
    let vision = ColorVision {
        deficiency: ColorDeficiency::Achromat,
        simulate: true,
        strength: 1.0,
    };
    let grey = access::apply_color_vision(vision, [0.9, 0.5, 0.1]);
    assert!((grey[0] - grey[2]).abs() < 0.01);

    assert_eq!(SubtitleTrack::parse(TRACK).unwrap().len(), 2);
    assert!(SubtitleTrack::parse("no subtitles").is_err());
    assert!(SubtitleTrack::load("missing.srt").is_err());

    let game = Talk::default();
    let done = game.done.clone();
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert!(done.get());
}
