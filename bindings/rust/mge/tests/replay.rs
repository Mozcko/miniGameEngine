//! Replays (mirrors tests/c/test_c_replay.c)
use mge::replay::{self, ReplayMode};
use mge::{App, Config, Game};
use std::cell::RefCell;
use std::path::PathBuf;
use std::rc::Rc;

#[derive(Debug, Clone, Default)]
struct Outcome {
    state: u64,
    steps: u32,
    frames: u64,
    frame_count: u64,
    diverged_at: Option<u64>,
}

struct Dice {
    path: PathBuf,
    play: bool,
    wrong: Option<u32>,
    outcome: Rc<RefCell<Outcome>>,
}

impl Game for Dice {
    fn init(&mut self, app: &mut App) -> bool {
        assert!(replay::play(app, &self.path.join("nothing"), false).is_err());
        assert_eq!(replay::mode(app), ReplayMode::Off);
        if self.play {
            replay::play(app, &self.path, false).unwrap();
            assert_eq!(replay::mode(app), ReplayMode::Playing);
        } else {
            replay::record(app, &self.path).unwrap();
            assert_eq!(replay::mode(app), ReplayMode::Recording);
        }
        let now = if self.play { 1 } else { 1234567890123 };
        self.outcome.borrow_mut().state = replay::value(app, "seed", now);
        true
    }

    fn fixed_update(&mut self, _app: &mut App, _dt: f32) {
        let mut outcome = self.outcome.borrow_mut();
        outcome.state = outcome
            .state
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        if self.wrong == Some(outcome.steps) {
            outcome.state = outcome.state.wrapping_add(1);
        }
        outcome.steps += 1;
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        let outcome = self.outcome.borrow();
        replay::add_state(app, &outcome.state.to_le_bytes());
        if !self.play && outcome.steps >= 5 {
            app.request_stop();
        }
    }

    fn shutdown(&mut self, app: &mut App) {
        let mut outcome = self.outcome.borrow_mut();
        outcome.frames = replay::frame(app);
        outcome.frame_count = replay::frame_count(app);
        outcome.diverged_at = replay::diverged_at(app);
    }
}

fn run(path: &std::path::Path, play: bool, wrong: Option<u32>) -> (i32, Outcome) {
    let outcome = Rc::new(RefCell::new(Outcome::default()));
    let game = Dice {
        path: path.to_owned(),
        play,
        wrong,
        outcome: outcome.clone(),
    };
    let code = mge::run(&Config::headless(0), game);
    let outcome = outcome.borrow().clone();
    (code, outcome)
}

#[test]
fn recorded_played_and_another_state() {
    let path = std::env::temp_dir().join(format!("mge-rust-{}.replay", std::process::id()));
    let (code, first) = run(&path, false, None);
    assert!(code == 0 && first.frames > 0);

    let (code, again) = run(&path, true, None);
    assert_eq!((code, again.diverged_at), (0, None));
    assert_eq!(
        (again.frames, again.frame_count),
        (first.frames, first.frames)
    );
    assert_eq!((again.state, again.steps), (first.state, first.steps));

    let (code, other) = run(&path, true, Some(2));
    std::fs::remove_file(&path).unwrap();
    assert_eq!(code, 1);
    assert!(other.diverged_at.unwrap() <= first.frames);
}
