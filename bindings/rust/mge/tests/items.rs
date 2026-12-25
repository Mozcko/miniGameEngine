//! Items, inventories and equipment (mirrors tests/c/test_c_items.c).
use mge::abilities;
use mge::attributes::{self, Attribute};
use mge::items::{self, ItemEvent, ItemEventKind};
use mge::{App, Config, Game};
use std::cell::RefCell;
use std::rc::Rc;

const ITEMS: &str = r#"{"format": "mge-items", "version": 1, "items": {
    "potion": {"title": "Healing potion", "maxStack": 5, "weight": 0.5,
               "use": {"effects": ["mending"]}, "data": {"price": 3}},
    "sword": {"tags": ["weapon.sword"], "weight": 3,
              "equip": {"modifiers": [{"attribute": "power", "value": 5}]}}}}"#;

struct Shop {
    seen: Rc<RefCell<Vec<ItemEvent>>>,
}

impl Game for Shop {
    fn init(&mut self, app: &mut App) -> bool {
        let (hero, chest) = (app.create_entity(), app.create_entity());
        for (name, base) in [("health", 50.0), ("power", 10.0)] {
            attributes::define(app, hero, &Attribute::new(name, base)).unwrap();
        }
        let wrong = r#"{"format": "mge-items", "items": {"x": {"stack": 1}}}"#;
        assert!(items::add(app, wrong).is_err());
        assert!(items::load(app, "there/is/no/such.items.json").is_err());
        let path = std::env::temp_dir().join("mge_rust_515.items.json");
        std::fs::write(&path, ITEMS).unwrap();
        items::load(app, path.to_str().unwrap()).unwrap();
        std::fs::remove_file(&path).unwrap();
        let mending = r#"{"format": "mge-abilities", "effects": {"mending":
                         {"changes": [{"attribute": "health", "by": 10}]}}}"#;
        abilities::add(app, mending).unwrap();
        let potion = items::info(app, "potion").unwrap();
        assert_eq!(
            (potion.title.as_str(), potion.max_stack),
            ("Healing potion", 5)
        );
        assert_eq!(
            (potion.weight, potion.data.as_str()),
            (0.5, r#"{"price":3}"#)
        );
        assert_eq!(items::info(app, "unicorn"), None);

        assert_eq!(items::add_slots(app, hero, 4, "").unwrap(), 0);
        assert_eq!(
            items::add_equipment(app, hero, "hand", "weapon").unwrap(),
            4
        );
        assert_eq!(items::add_slots(app, chest, 1, "").unwrap(), 0);
        assert!(items::add_slots(app, chest, 0, "").is_err());
        assert_eq!(items::find(app, hero, "hand"), Some(4));
        assert_eq!(items::find(app, hero, "head"), None);

        assert_eq!(items::give(app, hero, "potion", 7), 7);
        assert_eq!(items::count(app, hero, "potion"), 7);
        assert_eq!(items::room(app, hero, "potion"), 13);
        assert_eq!(items::transfer(app, (hero, 0), (chest, 0), 3), 3);
        assert_eq!(items::transfer(app, (chest, 0), (hero, 1), items::ALL), 3);
        assert_eq!(items::split(app, hero, 1, 1), Some(2));
        assert_eq!(items::split(app, hero, 1, 100), None);
        assert_eq!(items::discard(app, hero, 2, items::ALL), 1);
        assert_eq!(items::take(app, hero, "potion", 100), 6);
        assert_eq!(items::give(app, hero, "potion", 1), 1);

        let seen = self.seen.clone();
        let sub = items::on_event(app, move |e| seen.borrow_mut().push(e.clone()));
        assert!(sub.is_some());
        assert_eq!(items::give(app, hero, "sword", 1), 1);
        assert_eq!(items::equip(app, hero, 1), Some(4));
        assert_eq!(attributes::value(app, hero, "power"), Some(15.0));
        assert_eq!(items::weight(app, hero), 3.5);
        let slots = items::slots(app, hero);
        assert_eq!(slots.len(), 5);
        assert_eq!((slots[4].item.as_str(), slots[4].count), ("sword", 1));
        assert_eq!(
            (slots[4].name.as_str(), slots[4].accepts.as_str()),
            ("hand", "weapon")
        );
        assert!(slots[4].equips && slots[4].instance.is_none());
        assert_eq!(items::slot(app, hero, usize::MAX), None);
        assert_eq!(items::unequip(app, hero, 4), Some(1));
        assert_eq!(attributes::value(app, hero, "power"), Some(10.0));

        assert!(items::use_item(app, hero, 0, None) && !items::use_item(app, hero, 1, None));
        assert_eq!(attributes::value(app, hero, "health"), Some(60.0));
        items::sort(app, hero);
        assert!(items::give_instance(app, hero, "sword", chest));
        assert_eq!(items::slot(app, hero, 1).unwrap().instance, Some(chest));
        true
    }
}

#[test]
fn inventories_and_equipment() {
    let seen = Rc::new(RefCell::new(Vec::new()));
    let shop = Shop { seen: seen.clone() };
    assert_eq!(mge::run(&Config::headless(3), shop), 0);
    let seen = seen.borrow();
    let kinds: Vec<_> = seen
        .iter()
        .map(|e| (e.kind, e.item.as_str(), e.slot))
        .collect();
    use ItemEventKind::*;
    let first = kinds.iter().position(|k| k.1 == "sword").unwrap();
    assert_eq!(
        kinds[first..first + 2],
        [(Added, "sword", 1), (Equipped, "sword", 4)]
    );
    assert!(kinds.contains(&(Used, "potion", 0)) && kinds.contains(&(Unequipped, "sword", 4)));
}
