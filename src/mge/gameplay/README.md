# `mge_gameplay`: gameplay building blocks (#505)

Headless (links `mge_core` only) and built in every configuration, including `-DMGE_BUILD_MODULES=OFF`. Tests are in
`tests/gameplay` (`mge_gameplay_tests`).

Link it with `mge_add_game(<name> ... MODULES ... gameplay)` or `target_link_libraries(<target> PRIVATE mge::gameplay)`.
`<mge/mge.h>` includes its headers when it is linked (`MGE_HAS_GAMEPLAY`).

| File | Contents |
|---|---|
| `Attributes.h/.cpp` | `Attributes` component (#513): numbers with a name and limits (`define`, `value`, `setBase`, `change`), and modifiers (`addModifier`, `removeModifiers(source)`, timed or until removed); `addAttributeSystem` and the `AttributeChanged` event |
| `AbilityData.h/.cpp` | `EffectDef`, `AbilityDef` and `AbilityLibrary` (#514); `parseAbilities` / `parseAbilityText`, their JSON Schema and `registerAbilityLoader` (hot reload) |
| `Abilities.h/.cpp` | `Abilities` component (what an entity knows, casts and has on it, and its tags), `AbilitySystem` (`cast`, `apply`, `remove`, `status`), `addAbilitySystem` and `AbilityEvent` |
| `ItemData.h/.cpp` | `ItemDef` and `ItemLibrary` (#515); `parseItems` / `parseItemText`, their JSON Schema and `registerItemLoader` (hot reload) |
| `Inventory.h/.cpp` | `Inventory` component (slots with stacks, equipment slots), `ItemSystem` (`give`, `take`, `move`, `split`, `equip`, `useItem`, `sort`…), `addItemSystem` and `ItemEvent` |
| `InventoryUi.h` | `ui::InventoryUi`: the slots on screen, with drag & drop and tooltips. Header only; the one file here that needs `mge_ui` |
| `DataReader.h` | Internal: reads the module's JSON files with `path: message` errors, and builds their schemas |
| `GameplayReflection.h/.cpp` | `registerGameplayComponents`: the module's components in scenes and saves |

## Attributes and modifiers
```cpp
mge::Attributes& stats = registry.add<mge::Attributes>(hero);
stats.define({"maxHealth", 100.0f});
stats.define({"health", 100.0f, 0.0f, mge::Attribute::kNoLimit, "maxHealth"}); // From 0 to maxHealth
stats.define({"strength", 10.0f});

stats.addModifier({"strength", mge::ModifierOp::Add, 5.0f, 0.0f, "sword"});       // Until removeModifiers("sword")
stats.addModifier({"strength", mge::ModifierOp::Percent, 0.2f, 10.0f, "potion"}); // +20 % for 10 seconds
stats.value("strength");         // 18
stats.change("health", -30.0f);  // Damage
```

A value comes about in this order, whatever the order in which the modifiers were added:

| Step | What | Example: strength 10 |
|---|---|---|
| 1 | Base + the sum of every `Add` | 10 + 5 + 1 = 16 |
| 2 | × (1 + the sum of every `Percent`), not under 0 | 16 × (1 + 0.25 + 0.25) = 24 |
| 3 | × each `Multiply` | 24 × 2 × 1.5 = 72 |
| 4 | An `Override` replaces all of that. The highest `priority` wins, and of those the last one added | 72 |
| 5 | Not over `max` or the value of `maxFrom`, then not under `min` | 72 |

- **Damage and healing** go through `change`, which moves the base and returns how much there was room for. When a maximum
  goes up, what the entity has stays the same.
- **Time and events:** `addAttributeSystem(world, &app.events())` takes time off the modifiers in the Fixed phase and emits
  one `AttributeChanged{entity, attribute, before, after}` for each value that changed since the step before.
- **Reading** by name compares strings. In a loop over many entities, `find(name)` once and use `value(index)`, if all of
  them define the same attributes in the same order.
- **Saves** keep everything, with the time left and the ids of the modifiers. `GameplayReflection.h` shows the JSON.

## Abilities and effects
What they do is data, in `*.abilities.json` files. `mge validate` checks them, and
[docs/schemas/abilities.schema.json](../../../docs/schemas/abilities.schema.json) gives an editor completion and descriptions.

```json
{
  "format": "mge-abilities", "version": 1,
  "effects": {
    "burning": {"duration": 3, "period": 0.5, "changes": [{"attribute": "health", "by": -1.5}],
                "tags": ["status.burning"], "stacking": "stack", "maxStacks": 3, "removes": ["status.frozen"]},
    "frozen": {"duration": 2, "modifiers": [{"attribute": "speed", "op": "percent", "value": -0.5}],
               "tags": ["status.frozen"]}
  },
  "abilities": {
    "fireball": {"costs": {"mana": 20}, "cooldown": 3, "charges": 2, "castTime": 0.5,
                 "blockedBy": ["status.stunned"], "effects": ["burning"]}
  }
}
```

```cpp
mge::AbilitySystem m_magic{&events()};                      // Member of the game
mge::registerAbilityLoader(assets());                       // onInit
m_magic.use(assets().load<mge::AbilityLibrary>("spells.abilities.json"));
mge::addAbilitySystem(world(), m_magic);                    // Before the attributes
mge::addAttributeSystem(world(), &events());

registry.add<mge::Abilities>(hero).grant("fireball");
if (m_magic.cast(registry, hero, "fireball", enemy) == mge::AbilityCheck::Cooldown) { /* Not yet */ }
m_magic.apply(registry, enemy, "burning", hero);            // Without an ability: a trap, a projectile
registry.get<mge::Abilities>(enemy).hasTag("status");       // Also true with "status.burning"
```

An **effect** has `modifiers`, which count while it lasts, and `changes`, which move the base of an attribute as damage and
healing do:

| Field | What |
|---|---|
| `duration`, `permanent` | Seconds, or until it is removed. With neither, it is instant: only its `changes`, once |
| `period` | Its `changes` come every so many seconds, the first time after one period. Without it, once at the start |
| `changes` | `by`, plus `times` × the value that the attribute `from` of whoever caused it has when it starts: `{"attribute": "health", "from": "power", "times": -1}` |
| `tags` | What its target is while it lasts |
| `needs`, `blockedBy` | Tags that the target must have, all of them, or can't have |
| `removes` | Ends the target's effects that have one of these tags |
| `stacking`, `maxStacks` | When it comes again: `refresh` (its time starts again), `stack` (that, and it counts once more), `separate` (another one with its own time), `ignore` |

An **ability** has `costs`, a `cooldown` for each of its `charges`, a `castTime`, `needs` and `blockedBy` for the tags of whoever
uses it, and `effects` on the target or `selfEffects`.

- **The cast** is paid for when it ends. It stops, for free, with `cancel`, or when a tag that blocks the ability appears.
- **Areas and projectiles** are the game's: an ability without `effects` that emits `AbilityEvent::Kind::Used`. The game finds
  who is there, and calls `apply`. `examples/spell_arena` does so for a bolt and a nova.
- **HUD:** `status(registry, entity, ability)` has the charges, the seconds until the next one, and why it can't be used now.
- **Events** come through the bus: casts that start, end or stop, effects that start, come again or end, with who caused them.
- **Hot reload** also reaches the effects that are on: their modifiers, tags and period change, and their time left stays.
  A file with mistakes is logged, and the one before stays. `add(library)` puts more on top of the file.
- **Saves** have the `Abilities` component: what is known, cooldowns, the cast and the effects with their time left. The
  modifiers are in `Attributes`, so save both.

## Items, inventories and equipment
What items are is data, in `*.items.json` files. `mge validate` checks them, and their schema is
[docs/schemas/items.schema.json](../../../docs/schemas/items.schema.json).

```json
{
  "format": "mge-items", "version": 1,
  "items": {
    "potion": {"title": "Healing potion", "tags": ["potion"], "maxStack": 10, "weight": 0.5,
               "use": {"effects": ["mending"]}},
    "sword": {"title": "Iron sword", "tags": ["weapon.sword"], "weight": 3,
              "equip": {"modifiers": [{"attribute": "strength", "value": 5}]},
              "data": {"icon": "sword", "price": 120}}
  }
}
```

```cpp
mge::ItemSystem m_items{&events()};                         // Member of the game
mge::registerItemLoader(assets());                          // onInit
m_items.use(assets().load<mge::ItemLibrary>("game.items.json"));
mge::addItemSystem(world(), m_items);                       // Before the attributes

mge::Inventory& bag = registry.add<mge::Inventory>(hero);   // A chest and a shop have one, too
bag.addSlots(20);
bag.addEquipment("hand", "weapon");                         // Takes what has that tag or a kind of it: "weapon.sword"

m_items.give(registry, hero, "potion", 3);                  // Returns how many there was room for
m_items.equip(registry, hero, slot);                        // The strength of its Attributes goes up by 5
m_items.useItem(registry, m_magic, hero, slot);             // Its effects are those of an AbilitySystem
m_items.move(registry, chest, 0, hero, 5);                  // What a drag & drop does
```

- **Slots** are places in `Inventory::slots`. `move` puts things in an empty one, joins stacks, or swaps two that are different;
  with a count, only so many go. Nothing is lost: what doesn't fit stays where it was. All of them return how many or where.
- **Equipment slots** put the modifiers of their item on the entity's `Attributes`, for as long as it is there. `give`, `take`
  and `count` leave them alone.
- **Items that aren't like the others** of their name (a sword with half its durability): `give(…, 1, instance)`, with an entity
  that has the components of the game for it. They don't stack. The game makes that entity, and destroys it.
- **`data`** is the game's own: icons, prices, sounds. `items.library().item("sword")->data["price"].asNumber()`.
- **Weight** is only added up: `weight(registry, hero)`. What too much of it does is for the game to say.
- **Events** come through the bus: added, removed, equipped, unequipped, used.
- **Hot reload** also reaches what is worn. **Saves** have the `Inventory` component; the modifiers are in `Attributes`, so save both.

On screen, with `mge_ui`:
```cpp
mge::ui::InventoryUi m_bagUi;                               // Member. m_bagUi.drawItem = how an item looks
m_ui.beginPanel("bag", mge::ui::Anchor::Center, {460, 0});
const auto shown = m_bagUi.slots(m_ui, m_items, registry, hero, 0, 20);
m_bagUi.slots(m_ui, m_items, registry, chest, 0, 10);       // Drags go between them
m_ui.endPanel();
m_bagUi.drawDragged(m_ui, m_items, registry);               // After everything else
if (dropKey && shown.pointed >= 0) m_items.discard(registry, hero, shown.pointed);
```
It works with the mouse, and with arrows or a gamepad: confirm picks something up, and confirm again puts it. `examples/spell_arena`
has a bag with loot and equipment.
