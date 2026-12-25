//! Quests and objectives (mirrors tests/c/test_c_quests.c).
use mge::quests::{self, QuestEvent, QuestEventKind, QuestState};
use mge::{App, Config, Dialogue, DialogueStep, Game};
use std::cell::RefCell;
use std::rc::Rc;

const QUESTS: &str = r#"{"format": "mge-quests", "version": 1, "quests": {"wolves": {
    "title": "Wolves at the gate", "data": {"gold": 50}, "objectives": [
        {"name": "hunt", "title": "Kill the wolves", "timeLimit": 60,
         "count": {"event": "killed", "of": "wolf", "times": 3},
         "failWhen": [{"variable": "shepherd_dead"}]},
        {"name": "reward", "after": ["hunt"]},
        {"name": "revenge", "afterFailed": ["hunt"]}]}}}"#;

const TALK: &str = r#"title: A
---
<<if $quest_wolves == "inactive">>
<<set $rude to true>>
<<quest start wolves>>
<<endif>>
Shepherd: It is {$quest_wolves_hunt}.
<<wave>>
===
"#;

struct Story {
    seen: Rc<RefCell<Vec<QuestEvent>>>,
}

impl Game for Story {
    fn init(&mut self, app: &mut App) -> bool {
        let seen = self.seen.clone();
        assert!(quests::on_event(app, move |e| seen.borrow_mut().push(e.clone())).is_some());
        let wrong = r#"{"format": "mge-quests", "quests": {"x": {"objectives": []}}}"#;
        assert!(quests::add(app, wrong).is_err());
        assert!(quests::load(app, "there/is/no/such.quests.json").is_err());
        let path = std::env::temp_dir().join("mge_rust_516.quests.json");
        std::fs::write(&path, QUESTS).unwrap();
        quests::load(app, path.to_str().unwrap()).unwrap();
        std::fs::remove_file(&path).unwrap();
        assert_eq!(quests::quest(app, "dragons"), None);

        assert!(quests::can_start(app, "wolves") && quests::start(app, "wolves"));
        assert!(!quests::can_start(app, "wolves") && !quests::start(app, "wolves"));
        assert_eq!(quests::started(app), ["wolves"]);
        assert_eq!(quests::report(app, "killed", "bear", 1), 0);
        assert_eq!(quests::report(app, "killed", "wolf.white", 2), 1);
        let wolves = quests::quest(app, "wolves").unwrap();
        assert_eq!(
            (wolves.title.as_str(), wolves.data.as_str()),
            ("Wolves at the gate", r#"{"gold":50}"#)
        );
        assert_eq!(
            (wolves.state, wolves.objectives.len()),
            (QuestState::Active, 3)
        );
        let hunt = &wolves.objectives[0];
        assert_eq!(
            (hunt.name.as_str(), hunt.title.as_str()),
            ("hunt", "Kill the wolves")
        );
        assert_eq!(
            (hunt.state, hunt.count, hunt.times),
            (QuestState::Active, 2, 3)
        );
        assert_eq!(
            (hunt.left, hunt.optional, hunt.data.as_str()),
            (60.0, false, "null")
        );
        let saved = quests::save(app);
        assert_eq!(quests::report(app, "killed", "wolf", 1), 1);
        assert_eq!(quests::state(app, "wolves", "revenge"), QuestState::Skipped);
        assert!(quests::complete(app, "wolves", "reward"));
        assert_eq!(quests::state(app, "wolves", ""), QuestState::Done);

        assert!(quests::restore(app, "{}").is_err());
        quests::restore(app, &saved).unwrap();
        quests::set(app, "shepherd_dead", true);
        assert_eq!(quests::state(app, "wolves", "revenge"), QuestState::Active);
        assert!(quests::fail(app, "wolves", ""));
        assert_eq!(quests::state(app, "wolves", ""), QuestState::Failed);
        assert!(quests::reset(app, "wolves") && !quests::reset(app, "wolves"));

        quests::set(app, "level", 2.5);
        quests::set(app, "name", "Ana");
        quests::set(app, "shepherd_dead", false);
        assert_eq!(
            (quests::number(app, "level"), quests::string(app, "name")),
            (2.5, "Ana".into())
        );
        assert!(!quests::flag(app, "shepherd_dead") && !quests::flag(app, "nothing"));

        let mut talk = Dialogue::new(TALK).unwrap();
        quests::share_with_dialogue(app, &mut talk);
        assert!(talk.start("A"));
        assert_eq!(talk.advance(), DialogueStep::Command);
        assert!(quests::run_command(app, &mut talk) && quests::flag(app, "rude"));
        assert_eq!(talk.advance(), DialogueStep::Line);
        assert_eq!(talk.line_text(), "It is active.");
        assert_eq!(talk.advance(), DialogueStep::Command);
        assert!(!quests::run_command(app, &mut talk));
        true
    }
}

#[test]
fn quests_and_dialogues() {
    let seen = Rc::new(RefCell::new(Vec::new()));
    let story = Story { seen: seen.clone() };
    assert_eq!(mge::run(&Config::headless(3), story), 0);
    let seen = seen.borrow();
    let first: Vec<_> = seen
        .iter()
        .take(3)
        .map(|e| {
            (
                e.kind,
                e.quest.as_str(),
                e.objective.as_str(),
                e.count,
                e.times,
            )
        })
        .collect();
    use QuestEventKind::*;
    assert_eq!(
        first,
        [
            (Started, "wolves", "", 0, 0),
            (Started, "wolves", "hunt", 0, 3),
            (Progress, "wolves", "hunt", 2, 3)
        ]
    );
}
