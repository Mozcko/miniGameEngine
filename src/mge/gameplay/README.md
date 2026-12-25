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
| `QuestData.h/.cpp` | `QuestDef`, `ObjectiveDef` and `QuestLibrary` (#516); `parseQuests` / `parseQuestText`, their JSON Schema and `registerQuestLoader` (hot reload) |
| `Quests.h/.cpp` | `QuestLog` (`start`, `report`, `set`, `complete`, `fail`, `state`, `save`…), `addQuestSystem`, `QuestEvent`, and `shareWithDialogue` / `runQuestCommand` for dialogues |
| `FogOfWar.h/.cpp` | `FogOfWar` (#517): what each team sees of a grid of cells and what it has seen (`look`, `state`, `shareSight`, `save`); `FogViewer` component, `addFogSystem`, and `FogPicture` to draw it |
| `Selection.h/.cpp` | `Selectable` component, `ScreenView` (world ↔ screen), `Selection` (click, box, all of a kind, groups 0–9) and `SelectGesture` (presses → clicks, double clicks and boxes) |
| `GroupOrders.h/.cpp` | `GroupOrders`: groups of `NavAgent`s walk to a formation around obstacles (`move`, `stop`, `setCost`, `step`); `formationOffsets`, `UnitOrders` component, `addGroupOrderSystem` |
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

## Quests and objectives
What there is to do is data, in `*.quests.json` files. `mge validate` checks them, and their schema is
[docs/schemas/quests.schema.json](../../../docs/schemas/quests.schema.json).

```json
{
  "format": "mge-quests", "version": 1,
  "quests": {
    "wolves": {
      "title": "Wolves at the gate",
      "objectives": [
        {"name": "hunt", "title": "Kill the wolves",
         "count": {"event": "killed", "of": "wolf", "times": 3},
         "failWhen": [{"variable": "shepherd_dead"}]},
        {"name": "reward", "title": "Talk to the shepherd", "after": ["hunt"]},
        {"name": "revenge", "title": "Find who let them in", "afterFailed": ["hunt"]}
      ],
      "data": {"gold": 50}
    }
  }
}
```

```cpp
mge::QuestLog m_quests{&events()};                          // Member of the game
mge::registerQuestLoader(assets());                         // onInit
m_quests.use(assets().load<mge::QuestLibrary>("game.quests.json"));
mge::addQuestSystem(world(), m_quests);                     // Time limits, new data

m_quests.start("wolves");
m_quests.report("killed", "wolf");                          // Something happened. Also counts "wolf.white"
m_quests.set("shepherd_dead", true);                        // How something is: "hunt" fails, "revenge" begins
m_quests.complete("wolves", "revenge");                     // An objective without a count or conditions
events().subscribe<mge::QuestEvent>([&](const mge::QuestEvent& e) {
    if (e.quest == "wolves" && e.objective.empty() && e.kind == mge::QuestEvent::Kind::Done) { /* The gold */ }
});
```

The game never asks what comes next: it says what happens, and the log finds out what that means. An **objective** has:

| Field | What |
|---|---|
| `count` | Done after `report(event, of)` so many `times`. Without `of`, anything counts |
| `when` | Done when all of these hold (and `count`, if it has both). `{"variable": "level", "atLeast": 3}`, or `atMost`, `is`, `isNot`; alone, the variable must be true |
| `failCount`, `failWhen` | Failed after so many reports, or when one of these holds |
| `timeLimit` | Seconds from when it becomes active until it fails |
| `after`, `afterFailed` | It becomes active when all of these are done, and all of those have failed. With `any`, one of them is enough. It is skipped when that can't be any more |
| `cancels` | Skipped once this one is done: for one of several ways |
| `optional` | The quest ends without it |
| `title`, `description`, `data` | For the player, and the game's own |

A **quest** starts with `start`, or by itself if it is `automatic`, when the quests of its `after` are done and its `when`
holds. It ends when nothing is left that isn't optional.

- **Failure** isn't always the end. If an objective fails that others have in their `afterFailed`, the quest goes on with
  those. If nobody waits for it, and it isn't optional, the quest has failed.
- **On screen:** `quests()` are those that have started, with the state and the count of each objective; `library().quest(name)`
  has the titles.
- **Saves** are `save()` and `load()`, variables included: in a `mge::ChapterState::extra`, or a save file of the game.
- **Hot reload** works in the middle of a quest: what is done or counted stays, new objectives begin.

### Quests in dialogues
A script (see `mge/core/dialogue`) starts quests and ends objectives with commands, and asks how they are:
```
Shepherd: Wolves took three sheep.
<<if $quest_wolves == "inactive">>
    -> I'll get them.
        <<quest start wolves>>
<<elseif $quest_wolves_reward == "active">>
    Shepherd: You did it!
    <<quest complete wolves reward>>
<<endif>>
```
```cpp
mge::shareWithDialogue(m_quests, runner);                   // Before runner.start(node)
…
case mge::DialogueRunner::Step::Command:
    if (!mge::runQuestCommand(m_quests, runner)) { /* A command of the game's own */ }
    break;
```

| Command | What |
|---|---|
| `<<quest start wolves>>` | As `start` |
| `<<quest complete wolves reward>>`, `<<quest fail wolves hunt>>` | An objective. Without one, the whole quest |
| `<<quest report talked shepherd 1>>` | As `report`. Once, without the number |
| `<<quest reset wolves>>` | As if it had never started |

`shareWithDialogue` puts the state of each quest in `$quest_<name>`, and of each objective in `$quest_<name>_<objective>`:
`"inactive"`, `"active"`, `"done"`, `"failed"` or `"skipped"`. The other variables of the script go to the log, so a `when` can look
at what the player said. `runQuestCommand` does it before and after a command. `examples/dialogue` has a quest whose guard can
let the player in, or not.

## Strategy games
Three tools that don't need each other, for games that are seen from above. All of them work on the ground plane (x and z)
and a grid of cells, where `NavGridMapping{origin, cellSize}` says which cell a place is in. `examples/outpost` uses the three.

### Fog of war
```cpp
mge::FogOfWar fog({128, 128});                       // All hidden and flat
fog.setHeight({40, 12}, mge::FogOfWar::kWall);       // Nobody sees over it. With numbers: hills
registry.add<mge::FogViewer>(scout, {8.0f, 0});      // Radius in cells, team
mge::addFogSystem(world(), fog, mapping);            // Fixed phase, after whatever moves things

if (!fog.visible(glm::ivec2(mapping.toGrid(enemyPosition)), 0)) { /* Don't draw it */ }
```
- A cell is `Hidden`, `Explored` (seen before) or `Visible`, for each of 8 teams. `shareSight(1, 0)`: what team 1 sees also
  counts for team 0.
- **Sight:** a cell that is higher than the viewer's eyes (its ground + `eyeHeight`) is seen, but hides what is behind it.
  Sight on flat ground is symmetric: if A sees B, B sees A. An infinite `eyeHeight` sees over everything.
- **Without entities:** `look(number, cell, how)` and `forget(number)`.
- **On screen:** `FogPicture picture;` and, per frame, `if (picture.update(fog, team, dt))` upload `picture.pixels()`: one RGBA
  pixel per cell, black with an alpha that fades. Drawn with a linear filter, its edges are soft.
- **Cost:** only viewers that changed cell look again. One with a radius of 10 takes about 4 µs.
- `save()` / `load()` keep what was explored. `explore` and `exploreAll` are for a map that the player finds.

### Choosing units
```cpp
registry.add<mge::Selectable>(soldier, {0.5f, 0});   // Radius, team; then kind and priority
mge::Selection selection;                            // Of team 0. Another one with `filter`: what the fog hides
mge::SelectGesture gesture;

const mge::ScreenView view(mge::cameraMatrices(world(), camera, viewport()), viewport());
gesture.press(mouse);                                // When the button goes down
gesture.move(mouse);                                 // While it is down. gesture.box() is the rectangle to draw
if (auto done = gesture.release(mouse, time().unscaledElapsed())) {
    selection.apply(registry, view, *done, shift ? mge::SelectMode::Toggle : mge::SelectMode::Replace);
}
```
- A click takes the one under the pointer, or the nearest within 4 pixels. A double click takes all of its `kind` on the screen.
  A box takes only those with the highest `priority` in it: units before buildings.
- `store(registry, 1)` and `recall(registry, 1)` are the groups of the number keys.
- `entities(registry)` has only those that still exist. `Selectable::selected` is for drawing a ring.
- `view.ground(mouse)` is the place under the pointer, and `mge::entityAt(registry, view, mouse)` the unit, of any team.

### Orders for groups
```cpp
mge::GroupOrders orders;
orders.setMap({128, 128}, costs, mapping);           // As for findGridPath: <= 0 blocked, else the cost of a cell
registry.add<mge::NavAgent>(soldier, {});            // Speed, radius…
mge::addGroupOrderSystem(world(), orders);           // Fixed phase

mge::GroupOrders::Options how;
how.formation = mge::Formation::Wedge;               // Box, Line, Column, Wedge, Circle
how.queue = shift;                                   // After what they are doing
orders.move(registry, selection.entities(registry), target, how);
```
- Each unit gets its own place in the formation, one that it can walk to: a formation that doesn't fit wraps around walls.
  They go through a flow field that the whole group shares, and don't walk through each other.
- With `keepTogether` (the default) all are as fast as the slowest one. `facing` turns the formation; without it, it faces the
  way they go.
- `setCost(cell, 0)` when something is built: those on their way go around it, and those that can't get there any more go
  as close as they can.
- `UnitOrders::hold = true` makes a unit stand still, because it shoots or so. `stop` ends its orders, and is also for a unit
  that the game puts elsewhere. `UnitOrders::moving()` says if it is on its way.
- **Cost:** 500 units take about 0.35 ms per step while they walk. An order for all of them, across a map of 256 × 256, takes
  about 16 ms, once.

`FogViewer`, `Selectable`, `NavAgent` and `UnitOrders` are saved with scenes: units go on with their orders after a load.
