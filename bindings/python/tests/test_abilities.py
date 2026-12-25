"""Abilities, effects and tags (mirrors tests/c/test_c_abilities.c)"""

import pytest

import mge
from mge import Abilities, AbilityCheck, AbilityEventKind, Attributes

SPELLS = """{"format": "mge-abilities", "version": 1,
    "effects": {
        "burning": {"duration": 1, "period": 0.05, "tags": ["status.burning"], "stacking": "stack",
                    "changes": [{"attribute": "health", "by": -1}], "blockedBy": ["immune.fire"]},
        "shield": {"permanent": true, "modifiers": [{"attribute": "armor", "value": 5}]}},
    "abilities": {
        "fireball": {"costs": {"mana": 20}, "cooldown": 30, "castTime": 0.1, "effects": ["burning"]},
        "guard": {"selfEffects": ["shield"], "cooldown": 5, "charges": 2}}}"""


def fighter(world):
    entity = world.create()
    stats = Attributes()
    for name, base in (("health", 100), ("mana", 100), ("armor", 0)):
        stats.define(name, base)
    world.add(entity, stats)
    abilities = Abilities()
    abilities.grant("fireball")
    abilities.grant("guard")
    world.add(entity, abilities)
    return entity


def test_casting_and_effects(tmp_path):
    app = mge.Application(headless=True)
    world, magic = app.world, app.abilities
    with pytest.raises(ValueError, match="/abilities/x/cost: unknown member"):
        magic.add('{"format": "mge-abilities", "abilities": {"x": {"cost": 1}}}')
    with pytest.raises(mge.EngineError):
        magic.load("there/is/no/such.abilities.json")
    path = tmp_path / "spells.abilities.json"
    path.write_text(SPELLS)
    magic.load(str(path))

    hero, enemy = fighter(world), fighter(world)
    abilities = world.get(hero, Abilities)
    assert abilities.known == ["fireball", "guard"]
    assert magic.cast(hero, "dance") == AbilityCheck.UNKNOWN
    assert magic.can_cast(hero, "fireball") == AbilityCheck.NO_TARGET
    assert magic.cast(hero, "guard") == AbilityCheck.OK
    status = magic.status(hero, "guard")
    assert (status.check, status.charges, status.max_charges) == (AbilityCheck.OK, 1, 2)
    assert status.recharge == status.cooldown == 5
    assert world.get(hero, Attributes)["armor"] == 5
    (shield,) = abilities.effects
    assert (shield.effect, shield.source, shield.stacks, shield.duration) == ("shield", hero, 1, 0)
    assert magic.remove_id(hero, shield.id) and not magic.remove_id(hero, shield.id)
    assert world.get(hero, Attributes)["armor"] == 0

    assert magic.apply(hero, "burning") and magic.apply(hero, "burning", source=None)
    (burning,) = abilities.effects
    assert (burning.source, burning.stacks, burning.remaining) == (None, 2, 1)
    assert abilities.has_tag("status") and not abilities.has_tag("status.wet")
    magic.update(0.5)
    assert world.get(hero, Attributes)["health"] == 80
    assert magic.remove_tagged(hero, "status") == 1 and magic.remove(hero, "burning") == 0
    abilities.add_tag("immune.fire")
    assert not magic.apply(hero, "burning", enemy)
    assert abilities.remove_tag("immune.fire") and not abilities.remove_tag("immune.fire")

    assert abilities.casting is None
    assert magic.cast(hero, "fireball", enemy) == AbilityCheck.OK
    assert abilities.casting == "fireball"
    assert abilities.cast_time == abilities.cast_left == pytest.approx(0.1)
    assert magic.cancel(hero) and not magic.cancel(hero)
    assert abilities.revoke("fireball") and not abilities.revoke("fireball")


def test_events():
    class Game(mge.Application):
        def on_init(self):
            self.seen = []
            self.abilities.add(SPELLS)
            self.hero, self.enemy = fighter(self.world), fighter(self.world)
            self.on_ability_event(self.event)
            assert self.abilities.cast(self.hero, "fireball", self.enemy) == AbilityCheck.OK

        def event(self, event):
            self.seen.append((event.kind, event.name))
            assert event.entity == (self.hero if event.name == "fireball" else self.enemy)
            assert event.other == (self.enemy if event.name == "fireball" else self.hero)
            assert event.stacks == 1 and event.reason == AbilityCheck.OK
            if event.kind == AbilityEventKind.EFFECT_ENDED:
                self.request_stop()

        def on_update(self, dt):
            if self.time.elapsed > 10:
                self.request_stop()

    game = Game(headless=True)
    assert game.run() == 0
    assert game.seen == [
        (AbilityEventKind.CAST_STARTED, "fireball"),
        (AbilityEventKind.USED, "fireball"),
        (AbilityEventKind.EFFECT_STARTED, "burning"),
        (AbilityEventKind.EFFECT_ENDED, "burning"),
    ]
    assert game.world.get(game.enemy, Attributes)["health"] == 80
