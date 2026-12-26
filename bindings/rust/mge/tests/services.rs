//! Platform services (mirrors tests/c/test_c_services.c)
use mge::services::*;

#[test]
fn local_services() {
    let folder = std::env::temp_dir().join(format!("mge-rust-services-{}", std::process::id()));
    let config = ServicesConfig {
        directory: folder.to_string_lossy().into_owned(),
        achievements: vec![
            Achievement {
                id: "first_win".into(),
                ..Default::default()
            },
            Achievement {
                id: "rich".into(),
                stat: "coins".into(),
                goal: 10.0,
                ..Default::default()
            },
        ],
        player_name: "Ana".into(),
        ..Default::default()
    };
    let mut s = Services::new(&config).unwrap();
    assert!(s.backend() == "local" && !s.has_overlay());
    assert!(!s.open_overlay(OverlayPage::Friends) && !s.open_url("https://example.com"));
    assert_eq!(
        (s.player_id(), s.player_name(), s.language()),
        ("local".into(), "Ana".into(), "en".into())
    );
    s.unlock("first_win").unwrap();
    assert!(s.unlock("missing").is_err());
    s.set_stat("coins", 5.0).unwrap();
    s.add_to_stat("coins", 7.0).unwrap();
    let unlocked = |id: &str| ServiceEvent::AchievementUnlocked(id.into());
    assert_eq!(s.update(0.1), [unlocked("first_win"), unlocked("rich")]);

    s.set_player_name("Eva");
    s.submit_score("race", 100, ScoreOrder::HigherIsBetter);
    s.set_player_name("Ana");
    let sent = s.submit_score("race", 50, ScoreOrder::HigherIsBetter);
    let asked = s.request_scores("race", ScoreView::Top, 10);
    let events = s.update(0.1);
    let expected = ServiceEvent::ScoreSubmitted {
        request: sent,
        board: "race".into(),
        ok: true,
        rank: 2,
    };
    assert_eq!(events[1], expected);
    let ServiceEvent::ScoresReceived {
        request, scores, ..
    } = &events[2]
    else {
        panic!("{events:?}");
    };
    assert!(*request == asked && scores.len() == 2);
    assert!(scores[0].player == "Eva" && scores[1].is_self && scores[1].score == 50);

    s.write_file("saves/a.sav", b"hello").unwrap();
    s.write_file("empty", &[]).unwrap();
    assert!(s.write_file("../a.sav", b"hello").is_err());
    assert_eq!(s.files(), ["empty", "saves/a.sav"]);
    assert_eq!(s.read_file("saves/a.sav").as_deref(), Some(&b"hello"[..]));
    assert_eq!(s.read_file("empty").as_deref(), Some(&[][..]));
    assert!(s.read_file("missing").is_none());
    s.delete_file("empty").unwrap();
    assert!(s.delete_file("empty").is_err());
    s.set_presence("status", "testing");
    s.sync().unwrap();
    drop(s);

    let mut s = Services::new(&config).unwrap();
    assert!(s.unlocked("rich") && s.stat("coins") == 12.0);
    s.reset_progress();
    assert!(!s.unlocked("rich"));
    drop(s);
    assert!(!restart_through_steam(480));
    std::fs::remove_dir_all(folder).unwrap();
}
