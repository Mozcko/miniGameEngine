//! 2D characters on skeletons (mirrors tests/c/test_c_rigs.c)
use mge::rigs::{Rig, RigGoal, RigPlace, RigPlay, RigPlayer};

const ARM: &str = r#"{"frameRate":10,"armature":[{"name":"arm","bone":[{"name":"root"},
    {"name":"hand","parent":"root","length":10,"transform":{"x":20}}],
    "animation":[{"name":"point","duration":10,"playTimes":1}]}]}"#;

fn is_near(a: [f32; 2], b: [f32; 2]) -> bool {
    (a[0] - b[0]).abs() < 0.01 && (a[1] - b[1]).abs() < 0.01
}

#[test]
fn clips_layers_and_pieces() {
    assert!(Rig::load("rigs/missing_ske.json", None).is_err());
    assert!(!Rig::parse("{", "", None).unwrap_err().message.is_empty());
    let rig = Rig::load("rigs/fox_ske.json", None).unwrap();
    assert_eq!(rig.texture(), "rigs/fox_tex.png");
    let clips = rig.clips();
    assert!(clips.len() == 5 && clips[0].0 == "idle" && clips[0].1 > 1.0);
    assert_eq!(rig.skins(), ["default", "arctic"]);

    let mut fox = RigPlayer::new(&rig);
    drop(rig);
    assert_eq!(fox.clip(0).as_deref(), Some("idle"));
    assert!(fox.clip(1).is_none() && fox.finished(1));
    fox.play("run", &RigPlay::default()).unwrap();
    assert!(fox.play("swim", &RigPlay::default()).is_err());
    let mut over = RigPlay {
        layer: 1,
        joint: Some("wing"),
        ..Default::default()
    };
    assert!(fox.play("wave", &over).is_err());
    over.joint = Some("body");
    fox.play("wave", &over).unwrap();
    let mut steps = 0;
    for _ in 0..60 {
        fox.update(1.0 / 60.0);
        if fox.fired("step") {
            steps += 1;
            assert!(fox.events().iter().any(|e| e == "step"));
        }
    }
    assert!(steps >= 2);
    fox.set_speed(0.0, 0);
    fox.set_time(0.25, 0);
    fox.stop(1, 0.0);
    fox.update(0.1);
    assert!((fox.time(0) - 0.25).abs() < 0.001 && fox.clip(1).is_none());

    fox.set_skin("arctic").unwrap();
    assert!(fox.set_skin("desert").is_err());
    fox.set_piece("lantern", Some("")).unwrap();
    fox.set_piece("lantern", None).unwrap();
    assert!(fox.set_piece("lantern", Some("sword")).is_err());
    fox.set_color("eye", [1.0, 0.0, 0.0, 1.0]).unwrap();
    assert!(fox.set_color("hat", [1.0; 4]).is_err());
}

#[test]
fn joints_and_goals() {
    let rig = Rig::parse(ARM, "", Some("arm")).unwrap();
    let mut arm = RigPlayer::new(&rig);
    arm.update(0.0);
    let (at, tip) = arm.joint("hand", None).unwrap();
    assert!(is_near(at, [20.0, 0.0]) && is_near(tip, [30.0, 0.0]));
    assert!(arm.joint("foot", None).is_none());
    let place = RigPlace {
        position: [100.0, 50.0],
        scale: [-2.0, 2.0],
        ..Default::default()
    };
    let (at, _) = arm.joint("hand", Some(&place)).unwrap();
    assert!(is_near(at, [60.0, 50.0]));
    let target = place.to_local([60.0, 90.0]);
    assert!(is_near(target, [20.0, 20.0]));
    let goal = RigGoal {
        target,
        ..Default::default()
    };
    arm.set_goal("hand", Some(&goal)).unwrap();
    assert!(arm.set_goal("foot", Some(&goal)).is_err());
    arm.update(0.0);
    assert!(is_near(arm.joint("hand", None).unwrap().1, [20.0, 10.0]));
    arm.set_goal("hand", None).unwrap();
    arm.play("point", &RigPlay::default()).unwrap();
    arm.update(2.0);
    assert!(arm.finished(0));
    assert!(is_near(arm.joint("hand", None).unwrap().1, [30.0, 0.0]));
}
