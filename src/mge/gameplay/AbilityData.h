#pragma once

#include <mge/core/Json.h>
#include <mge/gameplay/Attributes.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What abilities and effects do, as data (#514): files `*.abilities.json`, format "mge-abilities", schema
// docs/schemas/abilities.schema.json, checked by `mge validate`. <mge/gameplay/Abilities.h> puts it to work.
//
//   {"format": "mge-abilities", "version": 1,
//    "effects": {
//      "burning": {"duration": 4, "period": 1, "changes": [{"attribute": "health", "by": -5}],
//                  "tags": ["status.burning"], "stacking": "stack", "maxStacks": 3, "removes":
//                  ["status.frozen"]},
//      "frozen": {"duration": 2, "modifiers": [{"attribute": "speed", "op": "percent", "value": -0.5}],
//                 "tags": ["status.frozen"], "blockedBy": ["status.burning"]}},
//    "abilities": {
//      "fireball": {"costs": {"mana": 20}, "cooldown": 3, "charges": 2, "castTime": 0.5,
//                   "blockedBy": ["status.stunned"], "effects": ["burning"]}}}
namespace mge {

    class AssetManager;

    // Tags are words with dots: "status.burning" is also "status". True if `tag` is `wanted` or a kind of it
    bool tagMatches(std::string_view tag, std::string_view wanted);

    // What moves the base value of an attribute, as damage and healing do
    struct EffectChange {
        std::string attribute;
        float by = 0.0f;
        // Plus this many times the value that attribute `from` has in whoever caused it, when it starts
        std::string from{};
        float times = 0.0f;
    };

    // What happens when an effect comes again to somebody who has it. All of its stacks share one time.
    enum class EffectStacking : std::uint8_t {
        Refresh,  // Its time starts again
        Stack,    // The same, and it's one more, up to maxStacks: modifiers and changes count that many times
        Separate, // Another one, with its own time, up to maxStacks (0 = any number)
        Ignore    // Nothing, until it's over
    };

    constexpr float kShortestPeriod = 0.01f; // Shorter ones would come many times in each step

    struct EffectDef {
        std::string name;
        // Without a duration it's instant: only `changes`, once. `permanent` = until it's removed
        float duration = 0.0f;
        bool permanent = false;
        float period = 0.0f; // Seconds between one time of `changes` and the next. 0 = once, at the start
        std::vector<AttributeModifier>
            modifiers; // While it lasts. Only attribute, op, value and priority count
        std::vector<EffectChange> changes;
        std::vector<std::string> tags;      // That its target has while it lasts
        std::vector<std::string> needs;     // Tags its target has to have, all of them
        std::vector<std::string> blockedBy; // Tags its target can't have, not one
        std::vector<std::string> removes;   // Ends the target's effects that have one of these tags
        EffectStacking stacking = EffectStacking::Refresh;
        int maxStacks = 0; // 0 = any number

        bool lasts() const { return permanent || duration > 0.0f; }
    };

    struct AbilityDef {
        std::string name;
        std::vector<std::pair<std::string, float>> costs; // Attribute, how much
        float cooldown = 0.0f; // Seconds until a charge is back, one after the other
        int charges = 1;
        float castTime = 0.0f; // Seconds. It's paid for and works at the end, unless something stops it
        std::vector<std::string> needs; // Of whoever uses it, also while casting
        std::vector<std::string> blockedBy;
        std::vector<std::string> effects;     // On the target, which it needs then
        std::vector<std::string> selfEffects; // On whoever uses it
    };

    struct AbilityLibrary {
        std::map<std::string, EffectDef, std::less<>> effects;
        std::map<std::string, AbilityDef, std::less<>> abilities;

        const EffectDef* effect(std::string_view name) const;
        const AbilityDef* ability(std::string_view name) const;
        // Adds what `other` has, and replaces what both have
        void merge(const AbilityLibrary& other);
    };

    // With an error it returns nothing and appends "path: message" lines to `errors` (if given)
    std::optional<AbilityLibrary> parseAbilities(const json::Value& value,
                                                 std::vector<std::string>* errors = nullptr);
    std::optional<AbilityLibrary> parseAbilityText(std::string_view text,
                                                   std::vector<std::string>* errors = nullptr);
    // The JSON Schema of the format (`mge validate --print-schema abilities`)
    json::Value abilitySchema();

    // As an asset, with hot reload: AbilitySystem::use(assets.load<AbilityLibrary>("spells.abilities.json")).
    // A file with errors is logged and doesn't replace the one before.
    void registerAbilityLoader(AssetManager& assets);

} // namespace mge
