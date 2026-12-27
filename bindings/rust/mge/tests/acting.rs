//! Overlays, gestures, faces, mouths and springs (mirrors tests/c/test_c_acting.c)
use mge::acting::{LayerBlend, SpringChain, VisemeTrack};
use mge::{App, Config, Entity, Game, Model};

const SKINNED: &[u8] = include_bytes!("../../../testdata/skinned.gltf");
const FACE: &[u8] = include_bytes!("../../../testdata/face.gltf");
const TAIL: &[u8] = include_bytes!("../../../testdata/tail.gltf");
const GESTURES: &str = r#"{"format":"mge-gestures","gestures":{
    "wave":{"clip":"Spin","blend":"additive"},"fly":{"clip":"Fly"}}}"#;
const PROUD: &str = r#"{"format":"mge-face","emotions":{"proud":{"turns":{"Bone":[-10,0,0]}}}}"#;

#[derive(Default)]
struct Stage {
    models: Vec<Model>,
    ana: Option<Entity>,
    bea: Option<Entity>,
    elapsed: f32,
    done: std::rc::Rc<std::cell::Cell<bool>>,
}

impl Game for Stage {
    fn init(&mut self, app: &mut App) -> bool {
        let mut body = Model::load_memory(app, SKINNED).unwrap();
        let mut head = Model::load_memory(app, FACE).unwrap();
        let (a, b) = (
            body.instantiate(app).unwrap(),
            head.instantiate(app).unwrap(),
        );
        self.models = vec![body, head];
        (self.ana, self.bea) = (Some(a), Some(b));

        let mut ana = app.actor(a);
        assert_eq!(ana.entity(), a);
        assert!(ana.gesture("nod", 1.0, 0.0).is_err()); // It knows none yet
        assert!(ana.load_gestures("no/such.gestures.json").is_err());
        assert!(ana.load_face("no/such.face.json").is_err());
        assert!(ana.face_from_model().is_err()); // Without morph targets
        assert!(ana
            .parse_gestures("{}")
            .unwrap_err()
            .message
            .contains("mge-gestures"));
        ana.basic_gestures("Bone", None, None).unwrap();
        ana.parse_gestures(GESTURES).unwrap();
        ana.gesture("nod", 1.0, 0.0).unwrap();
        ana.gesture("wave", 1.0, 0.8).unwrap();
        assert!(ana.gesture("fly", 1.0, 0.0).is_err()); // No such clip
        assert!(ana.is_gesturing(None) && ana.is_gesturing(Some("nod")));
        ana.stop_gesture(Some("nod"));
        ana.parse_face(PROUD).unwrap();
        ana.feel("proud", 0.8, 0.0).unwrap();
        assert!(ana.feel("angry", 1.0, 0.0).is_err());

        assert!(ana.set_attention(Some("Nose")).is_err());
        assert!(ana.attention_settings().is_err());
        assert_eq!(ana.attention_target(), None);
        ana.set_attention(Some("Bone")).unwrap();
        ana.set_attention_joint("Bone", 1.0, 40.0, 20.0).unwrap();
        assert!(ana.set_attention_joint("Body", 1.0, 40.0, 20.0).is_err());
        assert!(ana.look_at("it", a, None, 0.0, 1.0).is_err()); // At itself
        ana.look_at("bea", b, Some([0.0, 0.0, 9.0]), 1.0, 1.0)
            .unwrap();
        ana.look_at_point("noise", [-3.0, 0.5, 3.0], 2.0, 1.0)
            .unwrap();
        let mut settings = ana.attention_settings().unwrap();
        assert!(settings.strength == 1.0 && settings.reach[0] > 90.0);
        settings.head_seconds = 0.2;
        ana.set_attention_settings(&settings).unwrap();
        assert_eq!(ana.attention_settings().unwrap(), settings);
        settings.reach[0] = -1.0;
        assert!(ana.set_attention_settings(&settings).is_err());

        let mut bea = app.actor(b);
        bea.face_from_model().unwrap();
        bea.set_idle_face(0.0, 0.0, 0.0, 7);
        bea.look(10.0, -5.0);
        bea.feel("angry", 0.6, 0.2).unwrap();
        let track = VisemeTrack::from_text("Mama, papa.", 0.3, "es").unwrap();
        assert!((track.duration() - 0.3).abs() < 1e-3);
        assert!(track.keys().iter().any(|k| k.viseme == "PP"));
        bea.speak(&track, 0.0).unwrap();
        assert!(bea.is_speaking());
        true
    }
    fn update(&mut self, app: &mut App, dt: f32) {
        self.elapsed += dt;
        let mut ana = app.actor(self.ana.unwrap());
        ana.clear_overlay();
        ana.overlay_clip(
            "Idle",
            self.elapsed,
            true,
            0.5,
            Some("Bone"),
            LayerBlend::Additive,
        )
        .unwrap();
        ana.overlay_turn("Bone", [10.0, 0.0, 0.0]).unwrap();
        assert!(ana
            .overlay_clip("Jump", 0.0, true, 1.0, None, LayerBlend::Replace)
            .is_err());
        if self.elapsed < 0.1 {
            assert!(ana.attention_target().map_or(true, |t| t == "noise"));
        } else {
            ana.look_away(Some("noise"));
        }
        let gaze = ana.attention_gaze();
        let looks = ana.attention_target().as_deref() == Some("bea")
            && gaze.weight > 0.5
            && gaze.head[0].abs() < 5.0
            && gaze.eyes[0].abs() < 5.0;
        let waved = looks && !ana.is_gesturing(Some("wave"));

        let mut bea = app.actor(self.bea.unwrap());
        bea.overlay_morph("mouthFrownLeft", 0.5, 1.0).unwrap();
        let angry = (bea.emotion("angry") - 0.6).abs() < 1e-3;
        let silent = !bea.is_speaking();
        if (angry && waved && silent) || self.elapsed > 5.0 {
            assert_eq!(bea.lids(), 0.0);
            assert!((0.0..=1.0).contains(&bea.viseme("PP")));
            assert_eq!(bea.viseme("zz"), 0.0);
            bea.blink();
            bea.voice_level(0.5);
            bea.follow_voice(0.0);
            bea.stop_speaking();
            self.done.set(angry && waved && silent);
            app.request_stop();
        }
    }
}

#[test]
fn acting() {
    assert!(VisemeTrack::load("no/such.visemes").is_err());
    assert!(VisemeTrack::parse("nothing of the kind").is_err());
    let stage = Stage::default();
    let done = stage.done.clone();
    assert_eq!(mge::run(&Config::headless(0), stage), 0);
    assert!(done.get());
}

#[derive(Default)]
struct Cat {
    model: Option<Model>,
    cat: Option<Entity>,
    time: f32,
    done: std::rc::Rc<std::cell::Cell<bool>>,
}

impl Game for Cat {
    fn init(&mut self, app: &mut App) -> bool {
        let mut model = Model::load_memory(app, TAIL).unwrap();
        let entity = model.instantiate(app).unwrap();
        self.model = Some(model);
        self.cat = Some(entity);
        let mut cat = app.actor(entity);
        let mut chain = SpringChain::default();
        assert!(chain.stiffness > 0.0 && chain.max_degrees > 0.0);
        assert!(cat.add_spring("Ear", &chain).is_err());
        assert!(cat.set_springs([0.0; 3], 1.0).is_err()); // None yet
        assert_eq!(cat.add_springs("TAIL", &chain), 1);
        chain.stiffness = 1.5;
        cat.add_spring("Tail_1", &chain).unwrap(); // The same one
        cat.add_spring_collider(Some("Head"), [0.0, -0.5, 0.0], None, 0.05)
            .unwrap();
        cat.add_spring_bone_collider("Head", "Tail_1", 0.01)
            .unwrap();
        assert!(cat.add_spring_collider(None, [0.0; 3], None, -1.0).is_err());
        cat.set_springs([-9.0, 0.0, 0.0], 1.0).unwrap();
        cat.reset_springs();
        assert!(cat.joint("Ear").is_none());
        true
    }
    fn update(&mut self, app: &mut App, dt: f32) {
        self.time += dt;
        let mut cat = app.actor(self.cat.unwrap());
        let (Some(head), Some(end)) = (cat.joint("Head"), cat.joint("Tail_3")) else {
            return;
        };
        let blown = head.position[0] - end.position[0] > 0.03; // By the wind
        if blown || self.time > 5.0 {
            assert!((head.position[1] - 1.0).abs() < 1e-3);
            cat.clear_springs();
            self.done.set(blown);
            app.request_stop();
        }
    }
}

#[test]
fn springs() {
    let cat = Cat::default();
    let done = cat.done.clone();
    assert_eq!(mge::run(&Config::headless(0), cat), 0);
    assert!(done.get());
}
