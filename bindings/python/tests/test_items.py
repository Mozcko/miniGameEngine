"""Items, inventories and equipment (mirrors tests/c/test_c_items.c)"""

import pytest

import mge
from mge import Attributes, Inventory, ItemEventKind

ITEMS = """{"format": "mge-items", "version": 1, "items": {
    "potion": {"title": "Healing potion", "tags": ["potion"], "maxStack": 5, "weight": 0.5,
               "use": {"effects": ["mending"]}, "data": {"price": 3}},
    "sword": {"tags": ["weapon.sword"], "weight": 3,
              "equip": {"modifiers": [{"attribute": "power", "value": 5}]}}}}"""
EFFECTS = """{"format": "mge-abilities", "effects": {
    "mending": {"changes": [{"attribute": "health", "by": 10}]}}}"""


def make_hero(world):
    hero = world.create()
    stats = Attributes()
    stats.define("health", 50)
    stats.define("power", 10)
    world.add(hero, stats)
    bag = Inventory(4)
    assert bag.add_equipment("hand", "weapon") == 4
    world.add(hero, bag)
    return hero


def test_the_data(tmp_path):
    items = mge.Application(headless=True).items
    with pytest.raises(ValueError, match="/items/x/stack: unknown member"):
        items.add('{"format": "mge-items", "items": {"x": {"stack": 1}}}')
    with pytest.raises(mge.EngineError):
        items.load("there/is/no/such.items.json")
    path = tmp_path / "game.items.json"
    path.write_text(ITEMS)
    items.load(str(path))
    potion = items.item("potion")
    assert (potion.name, potion.title, potion.description) == ("potion", "Healing potion", "")
    assert (potion.tags, potion.max_stack, potion.weight) == (["potion"], 5, 0.5)
    assert potion.data == {"price": 3}
    assert items.item("sword").data is None and items.item("unicorn") is None


def test_inventories():
    app = mge.Application(headless=True)
    world, items = app.world, app.items
    items.add(ITEMS)
    app.abilities.add(EFFECTS)
    hero, chest = make_hero(world), world.create()
    world.add(chest, Inventory())
    bag, box = world.get(hero, Inventory), world.get(chest, Inventory)
    assert box.add_slots(1) == 0 and box.add_slots(2, "potion") == 1 and len(box) == 3
    assert box[1].accepts == "potion" and not box[1].equips
    with pytest.raises(ValueError):
        box.add_slots(0)
    with pytest.raises(ValueError):
        Inventory(-1)
    with pytest.raises(IndexError):
        box[3]
    assert (len(bag), bag.find("hand"), bag.find("head")) == (5, 4, None)
    assert (bag[-1].name, bag[-1].accepts, bag[-1].equips) == ("hand", "weapon", True)

    assert items.give(hero, "potion", 7) == 7
    assert bag.count("potion") == 7 and items.room(hero, "potion") == 13
    assert [slot.count for slot in bag.slots] == [5, 2, 0, 0, 0]
    assert items.move(hero, 0, chest, 0, 3) == 3
    assert items.move(chest, 0, hero, 1) == 3
    assert items.split(hero, 1, 1) == 2 and items.split(hero, 1, 100) is None
    assert items.discard(hero, 2) == 1 and items.discard(hero, 1, 2) == 2
    assert items.take(hero, "potion", 100) == 4
    assert items.give(hero, "potion") == 1

    power = lambda: world.get(hero, Attributes)["power"]
    assert items.give(hero, "sword") == 1
    assert items.equip(hero, 0) is None and items.equip(hero, 1) == 4
    assert power() == 15 and items.weight(hero) == 3.5
    assert bag[4] and not bag[1] and bag[4].instance is None
    assert items.unequip(hero, 4) == 1 and items.unequip(hero, 4) is None
    assert power() == 10

    assert items.use(hero, 0) and not items.use(hero, 1)
    assert world.get(hero, Attributes)["health"] == 60 and bag.count("potion") == 0
    items.sort(hero)
    assert bag[0].item == "sword"
    assert items.give(hero, "sword", instance=chest) == 1
    assert bag[1].instance == chest

    # New data: what is on changes with it
    items.equip(hero, 0)
    items.add(ITEMS.replace('"value": 5', '"value": 8'))
    items.update()
    assert power() == 18


def test_events():
    seen = []

    class Shop(mge.Application):
        def on_init(self):
            self.on_item_event(lambda e: seen.append((e.kind, e.entity, e.item, e.count, e.slot, e.instance)))
            self.items.add(ITEMS)
            self.hero = make_hero(self.world)
            self.items.give(self.hero, "sword")
            self.items.equip(self.hero, 0)
            return True

    app = Shop(headless=True, max_frames=3)
    app.run()
    assert seen == [
        (ItemEventKind.ADDED, app.hero, "sword", 1, 0, None),
        (ItemEventKind.EQUIPPED, app.hero, "sword", 1, 4, None),
    ]
