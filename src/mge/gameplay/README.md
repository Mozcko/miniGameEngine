# `mge_gameplay`: gameplay building blocks (#505)

Headless (links `mge_core` only) and built in every configuration, including `-DMGE_BUILD_MODULES=OFF`. Tests are in
`tests/gameplay` (`mge_gameplay_tests`).

Link it with `mge_add_game(<name> ... MODULES ... gameplay)` or `target_link_libraries(<target> PRIVATE mge::gameplay)`.
`<mge/mge.h>` includes its headers when it is linked (`MGE_HAS_GAMEPLAY`).

| File | Contents |
|---|---|
| `Attributes.h/.cpp` | `Attributes` component (#513): numbers with a name and limits (`define`, `value`, `setBase`, `change`), and modifiers (`addModifier`, `removeModifiers(source)`, timed or until removed); `addAttributeSystem` and the `AttributeChanged` event |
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
