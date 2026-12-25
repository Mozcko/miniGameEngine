"""Attributes and modifiers (mirrors tests/c/test_c_attributes.c)"""

import math

import pytest

import mge
from mge import Attributes, ModifierOp


def hero():
    stats = Attributes()
    stats.define("maxHealth", 100)
    stats.define("health", 100, min=0, max_from="maxHealth")
    stats.define("strength", 10)
    return stats


def test_values_and_modifiers():
    stats = hero()
    assert len(stats) == 3 and "strength" in stats and "luck" not in stats
    health = stats.attributes[1]
    assert (health.name, health.base, health.min, health.max_from) == ("health", 100, 0, "maxHealth")
    assert math.isinf(health.max)

    sword = stats.add_modifier("strength", ModifierOp.ADD, 5, source="sword")
    stats.add_modifier("strength", ModifierOp.PERCENT, 0.2, source="sword")
    stats.add_modifier("strength", ModifierOp.MULTIPLY, 2)
    assert stats["strength"] == stats.value("strength") == 36
    assert stats.base("strength") == 10
    assert stats.value("luck", -1) == -1
    with pytest.raises(KeyError):
        stats["luck"]
    assert stats.update_modifier(sword, 10, 0) and not stats.update_modifier(99, 1, 0)
    assert stats["strength"] == 48
    first = stats.modifiers[0]
    assert (first.id, first.attribute, first.op, first.value) == (sword, "strength", ModifierOp.ADD, 10)
    assert stats.remove_modifier(sword) and not stats.remove_modifier(sword)
    assert stats.remove_modifiers("sword") == 1
    stats.add_modifier("strength", ModifierOp.OVERRIDE, 1, priority=2)
    stats.add_modifier("strength", ModifierOp.OVERRIDE, 3)
    assert stats["strength"] == 1

    assert stats.change("health", -120) == -100
    stats.set_base("health", 500)
    assert stats["health"] == 100
    with pytest.raises(KeyError):
        stats.change("luck", 1)
    with pytest.raises(ValueError):
        stats.define("")
    with pytest.raises(ValueError):
        stats.add_modifier("strength", ModifierOp.ADD, math.nan)
    assert stats.remove("health") and not stats.remove("health")


def test_time_and_saves(tmp_path):
    world = mge.Application(headless=True).world
    entity = world.create()
    world.add(entity, hero())
    stats = world.get(entity, Attributes)
    stats.add_modifier("strength", ModifierOp.ADD, 5, duration=1, source="potion")
    stats.update(0.75)
    assert stats["strength"] == 15 and stats.modifiers[0].remaining == 0.25

    path = tmp_path / "hero.scene.json"
    world.save_scene(str(path))
    back = mge.Application(headless=True).world
    (loaded,) = back.load_scene(str(path))
    stats = back.get(loaded, Attributes)
    assert stats["strength"] == 15 and stats.modifiers[0].source == "potion"
    stats.update(0.25)
    assert stats["strength"] == 10


def test_changes():
    class Game(mge.Application):
        changes = []
        hit = False

        def on_init(self):
            self.hero = self.world.create()
            self.world.add(self.hero, hero())
            self.on_attribute_change(self.changed)

        def changed(self, entity, name, before, after):
            assert entity == self.hero
            self.changes.append((name, before, after))

        def on_update(self, dt):
            stats = self.world.get(self.hero, Attributes)
            if not self.hit and self.time.elapsed > 0.05:
                self.hit = True
                stats.add_modifier("strength", ModifierOp.ADD, 7, duration=0.1)
                stats.change("health", -10)
            if len(self.changes) == 3 or self.time.elapsed > 10:
                self.request_stop()

    game = Game(headless=True)
    assert game.run() == 0
    assert game.changes == [("health", 100, 90), ("strength", 10, 17), ("strength", 17, 10)]
