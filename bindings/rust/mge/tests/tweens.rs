//! Tweens, sequences and events in a headless app (mirrors tests/c/test_c_fx.c).
use mge::{App, Config, Ease, Game, Sequence, Tween};
use std::cell::{Cell, RefCell};
use std::rc::Rc;

#[derive(Default)]
struct Shared {
    tween_updates: Cell<u32>,
    tween_completes: Cell<u32>,
    last_value: Cell<f32>,
    sequence_calls: Cell<u32>,
    during_last: Cell<f32>,
    gate_open: Cell<bool>,
    events: RefCell<Vec<(u32, Vec<u8>)>>,
}

struct Fx {
    shared: Rc<Shared>,
    sequence: Option<Sequence>,
    forever: Option<mge::TweenId>,
    sub: Option<mge::Subscription>,
    frames: u32,
    elapsed: f32,
}

impl Game for Fx {
    fn init(&mut self, app: &mut App) -> bool {
        let s = self.shared.clone();
        let c = self.shared.clone();
        let tween = Tween {
            ease: Ease::OutQuad,
            ..Tween::new(2.0, 4.0, 0.05)
        };
        let id = app
            .tween(
                &tween,
                move |v| {
                    s.tween_updates.set(s.tween_updates.get() + 1);
                    s.last_value.set(v);
                },
                Some(Box::new(move || {
                    c.tween_completes.set(c.tween_completes.get() + 1)
                })),
            )
            .unwrap();
        assert!(app.tween_active(id));
        let forever = Tween {
            plays: -1,
            yoyo: true,
            ..tween
        };
        self.forever = app.tween(&forever, |_| {}, None);
        assert!(app.tween_count() >= 2);

        let mut seq = Sequence::new(app);
        let (a, b, d, g) = (
            self.shared.clone(),
            self.shared.clone(),
            self.shared.clone(),
            self.shared.clone(),
        );
        seq.call(move || a.sequence_calls.set(a.sequence_calls.get() + 1))
            .wait(0.02)
            .during(0.03, move |t| d.during_last.set(t))
            .wait_until(move || g.gate_open.get())
            .call(move || b.sequence_calls.set(b.sequence_calls.get() + 1))
            .set_loop(false)
            .play();
        self.sequence = Some(seq);

        let e = self.shared.clone();
        self.sub = app.subscribe(7, move |t, payload| {
            e.events.borrow_mut().push((t, payload.to_vec()))
        });
        app.publish(7, &42i32.to_le_bytes()); // Delivered now
        assert_eq!(self.shared.events.borrow().len(), 1);
        true
    }

    fn update(&mut self, app: &mut App, dt: f32) {
        self.frames += 1;
        self.elapsed += dt;
        if self.frames == 2 {
            app.emit(7, &5i32.to_le_bytes()); // Queued: after this update
            assert_eq!(self.shared.events.borrow().len(), 1);
        }
        if self.frames == 3 {
            assert_eq!(self.shared.events.borrow().len(), 2);
            assert!(app.unsubscribe(self.sub.take().unwrap()));
            app.emit(7, &[]);
        }
        if self.elapsed > 0.1 {
            self.shared.gate_open.set(true);
        }
        let done = self.shared.tween_completes.get() == 1
            && self.sequence.as_ref().unwrap().finished()
            && self.frames > 4;
        if done || self.elapsed > 5.0 {
            if let Some(f) = self.forever.take() {
                assert!(app.cancel_tween(f));
            }
            app.request_stop();
        }
    }
}

#[test]
fn tweens_sequences_and_events_run_on_the_app_clock() {
    let shared = Rc::new(Shared::default());
    let fx = Fx {
        shared: shared.clone(),
        sequence: None,
        forever: None,
        sub: None,
        frames: 0,
        elapsed: 0.0,
    };
    assert_eq!(mge::run(&Config::headless(0), fx), 0);

    assert!(shared.tween_updates.get() >= 2);
    assert_eq!(shared.tween_completes.get(), 1);
    assert!((shared.last_value.get() - 4.0).abs() < 1e-5);
    assert_eq!(shared.sequence_calls.get(), 2);
    assert!((shared.during_last.get() - 1.0).abs() < 1e-6);
    let events = shared.events.borrow();
    assert_eq!(events.len(), 2); // The one after unsubscribe never arrived
    assert_eq!(events[0], (7, 42i32.to_le_bytes().to_vec()));
    assert_eq!(events[1].1, 5i32.to_le_bytes().to_vec());
    // The closures were released with the app: only this test's Rc is left
    assert_eq!(Rc::strong_count(&shared), 1);
}
