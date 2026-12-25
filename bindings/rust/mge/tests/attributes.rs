//! Attributes and modifiers (mirrors tests/c/test_c_attributes.c).
use mge::attributes::{self, Attribute, Modifier, ModifierOp};
use mge::{App, Config, Entity, Game};
use std::cell::RefCell;
use std::rc::Rc;

type Changes = Rc<RefCell<Vec<(String, f32, f32)>>>;

struct Hero {
    entity: Entity,
    changes: Changes,
    hit: bool,
}

impl Game for Hero {
    fn init(&mut self, app: &mut App) -> bool {
        let hero = app.create_entity();
        self.entity = hero;
        attributes::define(app, hero, &Attribute::new("maxHealth", 100.0)).unwrap();
        let health = Attribute {
            min: 0.0,
            max_from: Some("maxHealth".into()),
            ..Attribute::new("health", 100.0)
        };
        attributes::define(app, hero, &health).unwrap();
        attributes::define(app, hero, &Attribute::new("strength", 10.0)).unwrap();
        assert!(attributes::define(app, hero, &Attribute::new("", 1.0)).is_err());
        assert_eq!(attributes::all(app, hero)[1], health);

        let sword = Modifier {
            attribute: "strength".into(),
            value: 5.0,
            source: "sword".into(),
            ..Default::default()
        };
        let id = attributes::add_modifier(app, hero, &sword).unwrap();
        let sharp = Modifier {
            op: ModifierOp::Percent,
            value: 0.2,
            ..sword.clone()
        };
        attributes::add_modifier(app, hero, &sharp).unwrap();
        assert!(attributes::add_modifier(app, hero, &Modifier::default()).is_none());
        assert_eq!(attributes::value(app, hero, "strength"), Some(18.0));
        assert_eq!(attributes::base(app, hero, "strength"), Some(10.0));
        assert_eq!(attributes::value(app, hero, "luck"), None);
        attributes::update_modifier(app, hero, id, 10.0, 0.0).unwrap();
        assert_eq!(attributes::value(app, hero, "strength"), Some(24.0));
        let active = attributes::modifiers(app, hero);
        assert_eq!(active.len(), 2);
        assert_eq!((active[0].id, active[0].modifier.value), (id, 10.0));
        assert_eq!(active[1].modifier, sharp);
        attributes::remove_modifier(app, hero, id).unwrap();
        assert!(attributes::remove_modifier(app, hero, id).is_err());
        assert_eq!(attributes::remove_modifiers(app, hero, "sword"), 1);

        assert_eq!(
            attributes::change(app, hero, "health", -120.0).unwrap(),
            -100.0
        );
        assert!(attributes::change(app, hero, "luck", 1.0).is_err());
        attributes::set_base(app, hero, "health", 500.0).unwrap();
        assert_eq!(attributes::value(app, hero, "health"), Some(100.0));

        let other = app.create_entity();
        attributes::define(app, other, &Attribute::new("a", 1.0)).unwrap();
        attributes::define(app, other, &Attribute::new("b", 1.0)).unwrap();
        attributes::remove(app, other, "a").unwrap();
        assert_eq!(attributes::all(app, other).len(), 1);
        attributes::remove_all(app, other).unwrap();
        assert!(attributes::all(app, other).is_empty());

        let changes = self.changes.clone();
        attributes::on_change(app, move |entity, name, before, after| {
            assert_eq!(entity, hero);
            changes.borrow_mut().push((name.into(), before, after));
        })
        .unwrap();
        true
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        let seen = self.changes.borrow().len();
        if !self.hit && app.elapsed() > 0.05 {
            self.hit = true;
            let potion = Modifier {
                attribute: "strength".into(),
                value: 7.0,
                duration: 0.1,
                ..Default::default()
            };
            attributes::add_modifier(app, self.entity, &potion).unwrap();
            attributes::change(app, self.entity, "health", -10.0).unwrap();
        }
        if seen == 3 || app.elapsed() > 10.0 {
            app.request_stop();
        }
    }
}

#[test]
fn attributes_and_modifiers() {
    let changes = Changes::default();
    let hero = Hero {
        entity: Entity::NULL,
        changes: changes.clone(),
        hit: false,
    };
    mge::run(&Config::headless(0), hero);
    let expected = [
        ("health".to_string(), 100.0, 90.0),
        ("strength".to_string(), 10.0, 17.0),
        ("strength".to_string(), 17.0, 10.0),
    ];
    assert_eq!(*changes.borrow(), expected);
}
