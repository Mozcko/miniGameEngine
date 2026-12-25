//! Abilities, effects and tags (mirrors tests/c/test_c_abilities.c).
use mge::abilities::{self, AbilityCheck, AbilityEventKind};
use mge::attributes::{self, Attribute};
use mge::{App, Config, Entity, Game};
use std::cell::RefCell;
use std::rc::Rc;

const SPELLS: &str = r#"{"format": "mge-abilities", "version": 1,
    "effects": {
        "burning": {"duration": 1, "period": 0.05, "tags": ["status.burning"], "stacking": "stack",
                    "changes": [{"attribute": "health", "by": -1}], "blockedBy": ["immune.fire"]},
        "shield": {"permanent": true, "modifiers": [{"attribute": "armor", "value": 5}]}},
    "abilities": {
        "fireball": {"costs": {"mana": 20}, "cooldown": 30, "castTime": 0.1, "effects": ["burning"]},
        "guard": {"selfEffects": ["shield"], "cooldown": 5, "charges": 2}}}"#;

type Seen = Rc<RefCell<Vec<(AbilityEventKind, String)>>>;

struct Duel {
    enemy: Entity,
    seen: Seen,
    health: Rc<RefCell<f32>>,
}

fn fighter(app: &mut App) -> Entity {
    let entity = app.create_entity();
    for (name, base) in [("health", 100.0), ("mana", 100.0), ("armor", 0.0)] {
        attributes::define(app, entity, &Attribute::new(name, base)).unwrap();
    }
    entity
}

impl Game for Duel {
    fn init(&mut self, app: &mut App) -> bool {
        let (hero, enemy) = (fighter(app), fighter(app));
        self.enemy = enemy;
        let wrong = r#"{"format": "mge-abilities", "abilities": {"x": {"cost": 1}}}"#;
        assert!(abilities::add(app, wrong).is_err());
        assert!(abilities::load(app, "there/is/no/such.abilities.json").is_err());
        let path = std::env::temp_dir().join("mge_rust_514.abilities.json");
        std::fs::write(&path, SPELLS).unwrap();
        abilities::load(app, path.to_str().unwrap()).unwrap();
        std::fs::remove_file(&path).unwrap();
        abilities::add(app, SPELLS).unwrap();

        for name in ["fireball", "guard", "dance"] {
            abilities::grant(app, hero, name).unwrap();
        }
        assert_eq!(
            abilities::cast(app, hero, "dance", None),
            AbilityCheck::Unknown
        );
        abilities::revoke(app, hero, "dance").unwrap();
        assert!(abilities::revoke(app, hero, "dance").is_err());
        assert_eq!(abilities::known(app, hero), ["fireball", "guard"]);
        assert_eq!(
            abilities::can_cast(app, hero, "fireball", None),
            AbilityCheck::NoTarget
        );
        assert_eq!(abilities::cast(app, hero, "guard", None), AbilityCheck::Ok);
        let status = abilities::status(app, hero, "guard");
        assert_eq!((status.charges, status.max_charges), (1, 2));
        assert_eq!((status.recharge, status.cooldown), (5.0, 5.0));
        assert_eq!(attributes::value(app, hero, "armor"), Some(5.0));
        let shield = abilities::effects(app, hero).remove(0);
        assert_eq!(
            (shield.effect.as_str(), shield.source),
            ("shield", Some(hero))
        );
        assert!(abilities::remove_id(app, hero, shield.id));
        assert!(!abilities::remove_id(app, hero, shield.id));

        assert!(abilities::apply(app, hero, "burning", None));
        assert!(abilities::apply(app, hero, "burning", None));
        let burning = abilities::effects(app, hero).remove(0);
        assert_eq!(
            (burning.stacks, burning.source, burning.remaining),
            (2, None, 1.0)
        );
        assert!(abilities::has_tag(app, hero, "status"));
        assert_eq!(abilities::remove_tagged(app, hero, "status"), 1);
        assert_eq!(abilities::remove(app, hero, "burning"), 0);
        abilities::add_tag(app, hero, "immune.fire").unwrap();
        assert!(!abilities::apply(app, hero, "burning", Some(enemy)));
        assert!(abilities::remove_tag(app, hero, "immune.fire"));

        assert!(abilities::casting(app, hero).is_none());
        assert!(!abilities::cancel(app, hero));
        assert_eq!(
            abilities::cast(app, hero, "fireball", Some(enemy)),
            AbilityCheck::Ok
        );
        assert_eq!(
            abilities::casting(app, hero),
            Some(("fireball".to_string(), 0.1, 0.1))
        );
        let seen = self.seen.clone();
        abilities::on_event(app, move |event| {
            if event.name == "fireball" {
                assert_eq!((event.entity, event.other), (hero, Some(enemy)));
            }
            seen.borrow_mut().push((event.kind, event.name.clone()));
        })
        .unwrap();
        true
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        let last = self.seen.borrow().last().cloned();
        let over = last.is_some_and(|e| e == (AbilityEventKind::EffectEnded, "burning".into()));
        let fired = self
            .seen
            .borrow()
            .iter()
            .any(|e| e.0 == AbilityEventKind::Used && e.1 == "fireball");
        if (over && fired) || app.elapsed() > 10.0 {
            *self.health.borrow_mut() = attributes::value(app, self.enemy, "health").unwrap();
            app.request_stop();
        }
    }
}

#[test]
fn abilities_and_effects() {
    let seen = Seen::default();
    let health = Rc::new(RefCell::new(0.0));
    let duel = Duel {
        enemy: Entity::NULL,
        seen: seen.clone(),
        health: health.clone(),
    };
    mge::run(&Config::headless(0), duel);
    let expected = [
        (AbilityEventKind::Used, "fireball"),
        (AbilityEventKind::EffectStarted, "burning"),
        (AbilityEventKind::EffectEnded, "burning"),
    ];
    let seen = seen.borrow();
    let last: Vec<_> = seen[seen.len() - 3..]
        .iter()
        .map(|e| (e.0, e.1.as_str()))
        .collect();
    assert_eq!(last, expected);
    assert_eq!(*health.borrow(), 80.0);
}
