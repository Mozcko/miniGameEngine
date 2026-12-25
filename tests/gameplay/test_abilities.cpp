#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>
#include <mge/gameplay/Abilities.h>
#include <mge/gameplay/GameplayReflection.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

// Abilities and timed effects defined in JSON (#514)

using namespace mge;
using Kind = AbilityEvent::Kind;

namespace {

    constexpr float kDt = 1.0f / 60.0f;

    const char* const kSpells = R"({
        "format": "mge-abilities", "version": 1,
        "effects": {
            "burning": {"duration": 4, "period": 1, "changes": [{"attribute": "health", "by": -5}],
                        "tags": ["status.burning"], "stacking": "stack", "maxStacks": 3,
                        "removes": ["status.frozen"], "blockedBy": ["immune.fire"]},
            "frozen": {"duration": 2, "tags": ["status.frozen"],
                       "modifiers": [{"attribute": "speed", "op": "percent", "value": -0.5}]},
            "stunned": {"duration": 1, "tags": ["status.stunned"], "stacking": "ignore"},
            "hit": {"changes": [{"attribute": "health", "by": -10, "from": "power", "times": -2}]},
            "bleeding": {"duration": 3, "period": 1, "changes": [{"attribute": "health", "by": -1}],
                         "stacking": "separate", "maxStacks": 2},
            "shield": {"permanent": true, "tags": ["shield"],
                       "modifiers": [{"attribute": "armor", "value": 5},
                                     {"attribute": "speed", "op": "multiply", "value": 0.5}],
                       "stacking": "stack"},
            "finisher": {"needs": ["status.stunned"], "changes": [{"attribute": "health", "by": -50}]}
        },
        "abilities": {
            "strike": {"effects": ["hit"], "cooldown": 1},
            "fireball": {"costs": {"mana": 20}, "cooldown": 3, "charges": 2, "castTime": 0.5,
                         "blockedBy": ["status.stunned"], "effects": ["hit", "burning"]},
            "guard": {"selfEffects": ["shield"]},
            "execute": {"needs": ["rage"], "effects": ["finisher"]},
            "blast": {"costs": {"mana": 10}}
        }
    })";

    struct Arena {
        Registry registry;
        EventBus events;
        AbilitySystem system{&events};
        std::vector<AbilityEvent> seen;
        Entity hero;
        Entity enemy;

        explicit Arena(const char* spells = kSpells) {
            std::vector<std::string> errors;
            const auto library = parseAbilityText(spells, &errors);
            for (const std::string& error : errors) {
                MESSAGE(error);
            }
            REQUIRE(library.has_value());
            system.use(*library);
            events.subscribe<AbilityEvent>([this](const AbilityEvent& event) { seen.push_back(event); });
            hero = fighter();
            enemy = fighter();
            Abilities& abilities = registry.add<Abilities>(hero);
            for (const char* name : {"strike", "fireball", "guard", "execute", "blast"}) {
                abilities.grant(name);
            }
        }
        Entity fighter() {
            const Entity entity = registry.create();
            Attributes& stats = registry.add<Attributes>(entity);
            stats.define({"health", 100.0f, 0.0f, 100.0f});
            stats.define({"mana", 50.0f, 0.0f, 50.0f});
            stats.define({"speed", 10.0f});
            stats.define({"armor", 0.0f});
            stats.define({"power", 5.0f});
            return entity;
        }
        float value(Entity entity, const char* name) { return registry.get<Attributes>(entity).value(name); }
        void run(float seconds, float dt = kDt) {
            const int steps = static_cast<int>(seconds / dt + 0.5f);
            for (int i = 0; i < steps; ++i) {
                system.update(registry, dt);
            }
        }
        // How many of these there were since the last call
        int count(Kind kind, const std::string& name = "") {
            events.dispatch();
            int found = 0;
            for (const AbilityEvent& event : seen) {
                found += event.kind == kind && (name.empty() || event.name == name) ? 1 : 0;
            }
            return found;
        }
    };

    std::vector<std::string> errorsOf(const std::string& effects, const std::string& abilities = "{}") {
        std::vector<std::string> errors;
        const auto library = parseAbilityText(R"({"format": "mge-abilities", "effects": )" + effects +
                                                  R"(, "abilities": )" + abilities + "}",
                                              &errors);
        CHECK(library.has_value() == errors.empty());
        return errors;
    }

} // namespace

TEST_CASE("Abilities: tags are words with dots (#514)") {
    CHECK(tagMatches("status.burning", "status.burning"));
    CHECK(tagMatches("status.burning", "status"));
    CHECK_FALSE(tagMatches("status", "status.burning"));
    CHECK_FALSE(tagMatches("statusquo", "status"));
    CHECK_FALSE(tagMatches("undead", "dead"));

    Abilities abilities;
    abilities.addTag("immune.fire");
    abilities.addTag("immune.fire");
    abilities.addTag("");
    CHECK(abilities.tags.size() == 1);
    CHECK(abilities.hasTag("immune"));
    CHECK_FALSE(abilities.hasTag("immune.ice"));
    CHECK_FALSE(abilities.removeTag("immune"));
    CHECK(abilities.removeTag("immune.fire"));
    CHECK_FALSE(abilities.hasTag("immune"));

    abilities.grant("a");
    abilities.grant("a");
    abilities.grant("");
    CHECK(abilities.known.size() == 1);
    CHECK(abilities.revoke("a"));
    CHECK_FALSE(abilities.revoke("a"));
}

TEST_CASE("Abilities: cooldown (#514)") {
    Arena arena;
    CHECK(arena.system.cast(arena.registry, arena.hero, "strike", arena.enemy) == AbilityCheck::Ok);
    CHECK(arena.value(arena.enemy, "health") == 80.0f); // 10 + 2 * power
    CHECK(arena.system.cast(arena.registry, arena.hero, "strike", arena.enemy) == AbilityCheck::Cooldown);
    CHECK(arena.value(arena.enemy, "health") == 80.0f);

    AbilityStatus status = arena.system.status(arena.registry, arena.hero, "strike");
    CHECK(status.check == AbilityCheck::Cooldown);
    CHECK(status.charges == 0);
    CHECK(status.maxCharges == 1);
    CHECK(status.recharge == 1.0f);
    CHECK(status.cooldown == 1.0f);

    // Exactly 60 steps of a 60th
    arena.run(1.0f - kDt);
    CHECK(arena.system.check(arena.registry, arena.hero, "strike", arena.enemy) == AbilityCheck::Cooldown);
    arena.run(kDt);
    CHECK(arena.system.check(arena.registry, arena.hero, "strike", arena.enemy) == AbilityCheck::Ok);
    status = arena.system.status(arena.registry, arena.hero, "strike");
    CHECK(status.check == AbilityCheck::Ok);
    CHECK(status.charges == 1);
    CHECK(status.recharge == 0.0f);
    CHECK(arena.count(Kind::Used, "strike") == 1);
}

TEST_CASE("Abilities: charges come back one after the other (#514)") {
    Arena arena(R"({"format": "mge-abilities",
                    "abilities": {"dash": {"cooldown": 2, "charges": 3}, "blink": {}}})");
    Abilities& abilities = arena.registry.get<Abilities>(arena.hero);
    abilities.grant("dash");
    abilities.grant("blink");
    const auto dash = [&] { return arena.system.cast(arena.registry, arena.hero, "dash"); };
    const auto charges = [&] { return arena.system.status(arena.registry, arena.hero, "dash").charges; };
    CHECK(dash() == AbilityCheck::Ok);
    arena.run(1.0f);
    CHECK(dash() == AbilityCheck::Ok); // The second one doesn't start the wait again
    CHECK(dash() == AbilityCheck::Ok);
    CHECK(dash() == AbilityCheck::Cooldown);
    CHECK(charges() == 0);
    arena.run(1.0f);
    CHECK(charges() == 1);
    CHECK(arena.system.status(arena.registry, arena.hero, "dash").recharge == doctest::Approx(2.0f));
    arena.run(2.0f);
    CHECK(charges() == 2);
    arena.run(2.0f);
    CHECK(charges() == 3);
    arena.run(2.0f);
    CHECK(charges() == 3);

    // One long step
    CHECK(dash() == AbilityCheck::Ok);
    CHECK(dash() == AbilityCheck::Ok);
    CHECK(dash() == AbilityCheck::Ok);
    arena.system.update(arena.registry, 5.0f);
    CHECK(charges() == 2);
    CHECK(arena.system.status(arena.registry, arena.hero, "dash").recharge == doctest::Approx(1.0f));

    // Without a cooldown it can be used all the time
    for (int i = 0; i < 5; ++i) {
        CHECK(arena.system.cast(arena.registry, arena.hero, "blink") == AbilityCheck::Ok);
    }
}

TEST_CASE("Abilities: what can't be used, and why (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    AbilitySystem& system = arena.system;
    CHECK(system.cast(registry, arena.hero, "teleport") == AbilityCheck::Unknown);
    CHECK(system.cast(registry, arena.enemy, "strike", arena.hero) == AbilityCheck::NotKnown);
    CHECK(system.cast(registry, kNullEntity, "strike", arena.hero) == AbilityCheck::NotKnown);
    CHECK(system.cast(registry, arena.hero, "strike") == AbilityCheck::Target);
    CHECK(system.status(registry, arena.hero, "strike").check == AbilityCheck::Ok); // With one it could
    CHECK(system.cast(registry, arena.hero, "execute", arena.enemy) == AbilityCheck::Tags);
    CHECK(system.status(registry, arena.enemy, "strike").maxCharges == 0);

    // What it costs. An ability without effects is the game's to carry out
    for (int i = 0; i < 5; ++i) {
        CHECK(system.cast(registry, arena.hero, "blast") == AbilityCheck::Ok);
    }
    CHECK(arena.value(arena.hero, "mana") == 0.0f);
    CHECK(system.cast(registry, arena.hero, "blast") == AbilityCheck::Cost);
    CHECK(arena.count(Kind::Used, "blast") == 5);
    registry.remove<Attributes>(arena.hero);
    CHECK(system.cast(registry, arena.hero, "blast") == AbilityCheck::Cost);

    // Tags of who uses it, and of the target
    registry.get<Abilities>(arena.hero).addTag("rage");
    CHECK(system.cast(registry, arena.hero, "execute", arena.enemy) == AbilityCheck::Ok);
    CHECK(arena.value(arena.enemy, "health") == 100.0f); // It isn't stunned
    CHECK(system.apply(registry, arena.enemy, "stunned"));
    CHECK(system.cast(registry, arena.hero, "execute", arena.enemy) == AbilityCheck::Ok);
    CHECK(arena.value(arena.enemy, "health") == 50.0f);
}

TEST_CASE("Abilities: casting takes time, and can be stopped (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    AbilitySystem& system = arena.system;
    const auto cast = [&] { return system.cast(registry, arena.hero, "fireball", arena.enemy); };
    CHECK(cast() == AbilityCheck::Ok);
    const Abilities& abilities = registry.get<Abilities>(arena.hero);
    CHECK(abilities.casting == "fireball");
    CHECK(abilities.castTime == 0.5f);
    CHECK(abilities.castTarget == arena.enemy);
    CHECK(system.cast(registry, arena.hero, "strike", arena.enemy) == AbilityCheck::Casting);
    arena.run(0.5f - kDt);
    CHECK(arena.value(arena.hero, "mana") == 50.0f); // It's paid for at the end
    CHECK(arena.value(arena.enemy, "health") == 100.0f);
    arena.run(kDt);
    CHECK(arena.value(arena.hero, "mana") == 30.0f);
    CHECK(arena.value(arena.enemy, "health") == 80.0f);
    CHECK(registry.get<Abilities>(arena.enemy).hasTag("status.burning"));
    CHECK(registry.get<Abilities>(arena.hero).casting.empty());
    CHECK(system.status(registry, arena.hero, "fireball").charges == 1);
    CHECK(arena.count(Kind::CastStarted) == 1);
    CHECK(arena.count(Kind::Used) == 1);

    // The game stops it: it moved
    CHECK_FALSE(system.cancel(registry, arena.hero));
    CHECK(cast() == AbilityCheck::Ok);
    arena.run(0.2f);
    CHECK(system.cancel(registry, arena.hero));
    CHECK(arena.count(Kind::CastCancelled) == 1);
    CHECK(arena.seen.back().reason == AbilityCheck::Ok);
    CHECK(arena.seen.back().other == arena.enemy);

    const auto stoppedBy = [&](AbilityCheck reason) {
        arena.seen.clear();
        arena.run(1.0f);
        CHECK(arena.count(Kind::Used) == 0);
        REQUIRE(arena.count(Kind::CastCancelled, "fireball") == 1);
        for (const AbilityEvent& event : arena.seen) {
            CHECK((event.kind != Kind::CastCancelled || event.reason == reason));
        }
        CHECK(registry.get<Abilities>(arena.hero).casting.empty());
        CHECK(arena.value(arena.hero, "mana") == 30.0f);
    };
    CHECK(cast() == AbilityCheck::Ok);
    CHECK(system.apply(registry, arena.hero, "stunned", arena.enemy));
    stoppedBy(AbilityCheck::Tags);

    // It had enough when it began
    CHECK(cast() == AbilityCheck::Ok);
    registry.get<Attributes>(arena.hero).define({"mana", 30.0f, 0.0f, 10.0f});
    arena.seen.clear();
    arena.run(1.0f);
    CHECK(arena.count(Kind::CastCancelled) == 1);
    registry.get<Attributes>(arena.hero).define({"mana", 30.0f, 0.0f, 50.0f});

    CHECK(cast() == AbilityCheck::Ok);
    registry.get<Abilities>(arena.hero).revoke("fireball");
    stoppedBy(AbilityCheck::NotKnown);
    registry.get<Abilities>(arena.hero).grant("fireball");

    CHECK(cast() == AbilityCheck::Ok);
    registry.destroy(arena.enemy);
    stoppedBy(AbilityCheck::Target);
}

TEST_CASE("Abilities: two that end in the same step (#514)") {
    // Each stuns the other: the first one gets there, and the other one is stopped
    Arena arena(R"({"format": "mge-abilities",
                    "effects": {"stun": {"duration": 1, "tags": ["stunned"]}},
                    "abilities": {"bash": {"castTime": 0.5, "blockedBy": ["stunned"], "effects": ["stun"]}}})");
    Registry& registry = arena.registry;
    registry.get<Abilities>(arena.hero).grant("bash");
    registry.add<Abilities>(arena.enemy).grant("bash");
    CHECK(arena.system.cast(registry, arena.hero, "bash", arena.enemy) == AbilityCheck::Ok);
    CHECK(arena.system.cast(registry, arena.enemy, "bash", arena.hero) == AbilityCheck::Ok);
    arena.run(0.5f);
    CHECK(registry.get<Abilities>(arena.enemy).hasTag("stunned"));
    CHECK_FALSE(registry.get<Abilities>(arena.hero).hasTag("stunned"));
    CHECK(registry.get<Abilities>(arena.enemy).casting.empty());
    CHECK(arena.count(Kind::Used) == 1);
    CHECK(arena.count(Kind::CastCancelled) == 1);

    // On someone without Abilities, while there are many
    const Entity dummy = registry.create();
    std::vector<Entity> crowd;
    for (int i = 0; i < 50; ++i) {
        crowd.push_back(registry.create());
        registry.add<Abilities>(crowd.back()).grant("bash");
        CHECK(arena.system.cast(registry, crowd.back(), "bash", dummy) == AbilityCheck::Ok);
    }
    arena.seen.clear();
    arena.run(0.5f);
    CHECK(arena.count(Kind::Used) == 50);
    CHECK(arena.count(Kind::EffectStarted) == 1);
    CHECK(arena.count(Kind::EffectAgain) == 49);
}

TEST_CASE("Effects: every period until they end (#514)") {
    Arena arena;
    CHECK(arena.system.apply(arena.registry, arena.enemy, "burning", arena.hero));
    CHECK(arena.value(arena.enemy, "health") == 100.0f);
    arena.run(1.0f - kDt);
    CHECK(arena.value(arena.enemy, "health") == 100.0f);
    arena.run(kDt);
    CHECK(arena.value(arena.enemy, "health") == 95.0f);
    arena.run(3.0f - kDt);
    CHECK(arena.value(arena.enemy, "health") == 85.0f);
    CHECK(arena.registry.get<Abilities>(arena.enemy).hasTag("status.burning"));
    arena.run(kDt); // The last one comes along with the end
    CHECK(arena.value(arena.enemy, "health") == 80.0f);
    CHECK_FALSE(arena.registry.get<Abilities>(arena.enemy).hasTag("status.burning"));
    arena.run(2.0f);
    CHECK(arena.value(arena.enemy, "health") == 80.0f);
    CHECK(arena.count(Kind::EffectStarted) == 1);
    CHECK(arena.count(Kind::EffectEnded) == 1);
    CHECK(arena.seen.back().other == arena.hero);

    // The same number of times whatever the steps are, also a single one that goes past the end
    for (const float dt : {0.02f, 0.35f, 1.7f, 10.0f}) {
        CAPTURE(dt);
        const Entity other = arena.fighter();
        CHECK(arena.system.apply(arena.registry, other, "burning"));
        arena.run(12.0f, dt);
        CHECK(arena.value(other, "health") == 80.0f);
    }
}

TEST_CASE("Effects: stacking (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    AbilitySystem& system = arena.system;
    const auto effects = [&] { return registry.get<Abilities>(arena.enemy).effects; };

    // Stack: up to three, which count that many times, and the time starts again
    for (int i = 0; i < 4; ++i) {
        CHECK(system.apply(registry, arena.enemy, "burning"));
    }
    REQUIRE(effects().size() == 1);
    CHECK(effects()[0].stacks == 3);
    arena.run(1.0f);
    CHECK(arena.value(arena.enemy, "health") == 85.0f);
    arena.run(2.5f);
    CHECK(arena.value(arena.enemy, "health") == 55.0f);
    CHECK(system.apply(registry, arena.enemy, "burning"));
    CHECK(effects()[0].remaining == 4.0f);
    CHECK(effects()[0].untilNext == doctest::Approx(0.5f)); // But not the wait for the next time
    CHECK(system.remove(registry, arena.enemy, "burning") == 1);
    CHECK(system.remove(registry, arena.enemy, "burning") == 0);
    CHECK(arena.count(Kind::EffectAgain) == 4);

    // Modifiers: an add of 5 three times is 15, a multiply by a half is an eighth
    for (int i = 0; i < 3; ++i) {
        CHECK(system.apply(registry, arena.enemy, "shield"));
    }
    CHECK(arena.value(arena.enemy, "armor") == 15.0f);
    CHECK(arena.value(arena.enemy, "speed") == doctest::Approx(10.0f / 8.0f));
    CHECK(registry.get<Attributes>(arena.enemy).modifiers().size() == 2);
    arena.run(20.0f); // Permanent
    CHECK(arena.value(arena.enemy, "armor") == 15.0f);
    CHECK(system.removeTagged(registry, arena.enemy, "shield") == 1);
    CHECK(arena.value(arena.enemy, "armor") == 0.0f);
    CHECK(arena.value(arena.enemy, "speed") == 10.0f);

    // Refresh (the default): one, whose time starts again
    CHECK(system.apply(registry, arena.enemy, "frozen"));
    CHECK(arena.value(arena.enemy, "speed") == 5.0f);
    arena.run(1.5f);
    CHECK(system.apply(registry, arena.enemy, "frozen"));
    CHECK(arena.value(arena.enemy, "speed") == 5.0f);
    CHECK(effects().size() == 1);
    CHECK(effects()[0].stacks == 1);
    arena.run(1.5f);
    CHECK(arena.value(arena.enemy, "speed") == 5.0f);
    arena.run(0.5f);
    CHECK(arena.value(arena.enemy, "speed") == 10.0f);
    CHECK(effects().empty());

    // Ignore: the first one goes on
    CHECK(system.apply(registry, arena.enemy, "stunned"));
    arena.run(0.5f);
    CHECK_FALSE(system.apply(registry, arena.enemy, "stunned"));
    arena.run(0.5f);
    CHECK(effects().empty());
    CHECK(system.apply(registry, arena.enemy, "stunned"));
    CHECK(system.remove(registry, arena.enemy, "stunned") == 1);

    // Separate: each with its own time, and the oldest one makes room for a third
    registry.get<Attributes>(arena.enemy).setBase("health", 100.0f);
    CHECK(system.apply(registry, arena.enemy, "bleeding"));
    const EffectId first = effects()[0].id;
    arena.run(0.5f);
    CHECK(system.apply(registry, arena.enemy, "bleeding"));
    arena.run(1.5f);
    CHECK(effects().size() == 2);
    CHECK(arena.value(arena.enemy, "health") == 97.0f);
    CHECK(system.apply(registry, arena.enemy, "bleeding"));
    REQUIRE(effects().size() == 2);
    CHECK(effects()[0].id != first);
    CHECK_FALSE(system.remove(registry, arena.enemy, first));
    CHECK(system.remove(registry, arena.enemy, effects()[0].id));
    CHECK(effects().size() == 1);
    arena.run(3.0f);
    CHECK(arena.value(arena.enemy, "health") == 94.0f);
}

TEST_CASE("Effects: tags block them and end others (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    CHECK(arena.system.apply(registry, arena.enemy, "frozen"));
    CHECK(arena.system.apply(registry, arena.enemy, "burning")); // Fire takes the ice away
    CHECK_FALSE(registry.get<Abilities>(arena.enemy).hasTag("status.frozen"));
    CHECK(arena.value(arena.enemy, "speed") == 10.0f);
    CHECK(arena.count(Kind::EffectEnded, "frozen") == 1);

    registry.add<Abilities>(registry.create()); // So that the ones that are there have moved
    registry.get<Abilities>(arena.hero).addTag("immune.fire");
    CHECK(arena.system.apply(registry, arena.hero, "frozen"));
    CHECK_FALSE(arena.system.apply(registry, arena.hero, "burning"));
    CHECK(registry.get<Abilities>(arena.hero).hasTag("status.frozen")); // Nothing at all happened

    // Nobody without tags is stunned
    const Entity dummy = arena.fighter();
    CHECK_FALSE(arena.system.apply(registry, dummy, "finisher"));
    CHECK_FALSE(registry.has<Abilities>(dummy));
    CHECK(arena.system.apply(registry, dummy, "hit", arena.hero)); // An instant one doesn't need Abilities
    CHECK_FALSE(registry.has<Abilities>(dummy));
    CHECK(arena.value(dummy, "health") == 80.0f);
    CHECK(arena.system.apply(registry, dummy, "hit")); // Nobody caused it: only what it always does
    CHECK(arena.value(dummy, "health") == 70.0f);

    CHECK_FALSE(arena.system.apply(registry, dummy, "poison"));
    CHECK_FALSE(arena.system.apply(registry, kNullEntity, "burning"));
    CHECK(arena.system.remove(registry, kNullEntity, "burning") == 0);

    // Without attributes there are still tags
    const Entity door = registry.create();
    CHECK(arena.system.apply(registry, door, "burning"));
    arena.run(1.5f);
    CHECK(registry.get<Abilities>(door).hasTag("status.burning"));
}

TEST_CASE("Abilities: new data changes what is on (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    for (const char* effect : {"burning", "burning", "burning", "stunned", "shield"}) {
        CHECK(arena.system.apply(registry, arena.enemy, effect, arena.hero));
    }
    CHECK(arena.system.apply(registry, arena.hero, "frozen"));
    CHECK(arena.system.cast(registry, arena.hero, "fireball", arena.enemy) == AbilityCheck::Ok);
    arena.run(0.25f);
    const auto changed = parseAbilityText(R"({"format": "mge-abilities", "effects": {
        "burning": {"duration": 2, "period": 0.5, "stacking": "stack", "maxStacks": 2, "tags": ["hot"],
                    "changes": [{"attribute": "health", "by": -1, "from": "power", "times": -1}]},
        "shield": {"duration": 5, "modifiers": [{"attribute": "armor", "value": 7}]},
        "frozen": {"permanent": true, "modifiers": [{"attribute": "speed", "value": -1}]}}})");
    REQUIRE(changed.has_value());
    arena.system.use(*changed);
    arena.system.update(registry, 0.0f); // Also while the game is paused
    const Abilities& abilities = registry.get<Abilities>(arena.enemy);
    REQUIRE(abilities.effects.size() == 2); // Nothing is stunned any more
    CHECK(abilities.effects[0].stacks == 2);
    CHECK(abilities.effects[0].remaining == 2.0f);
    CHECK(abilities.effects[0].untilNext == 0.5f);
    CHECK(abilities.hasTag("hot"));
    CHECK_FALSE(abilities.hasTag("status"));
    CHECK(arena.value(arena.enemy, "armor") == 7.0f);
    CHECK(arena.value(arena.enemy, "speed") == 10.0f);
    CHECK(registry.get<Attributes>(arena.enemy).modifiers().size() == 1);
    CHECK(arena.value(arena.hero, "speed") == 9.0f);
    CHECK(registry.get<Abilities>(arena.hero).effects[0].duration == 0.0f);

    arena.run(0.5f);
    CHECK(arena.value(arena.enemy, "health") == 88.0f);
    CHECK(registry.get<Abilities>(arena.hero).casting.empty()); // There are no fireballs either
    arena.run(4.5f);
    CHECK(registry.get<Abilities>(arena.enemy).effects.empty());
    CHECK(arena.value(arena.enemy, "health") == 52.0f);
    CHECK(arena.value(arena.enemy, "armor") == 0.0f);

    // Besides what there is
    AbilityLibrary more = *parseAbilityText(
        R"({"format": "mge-abilities", "abilities": {"wait": {}}, "effects": {"frozen": {}}})");
    arena.system.add(more);
    CHECK(arena.system.library().ability("wait"));
    CHECK(arena.system.library().effect("shield"));
    CHECK_FALSE(arena.system.library().effect("frozen")->permanent);
    arena.system.use(*changed); // They stay on top of what comes from a file that changes
    CHECK(arena.system.library().ability("wait"));
    CHECK_FALSE(arena.system.library().effect("frozen")->permanent);
}

TEST_CASE("Abilities: an effect that changes its data goes on (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    CHECK(arena.system.apply(registry, arena.enemy, "frozen"));
    CHECK(arena.system.apply(registry, arena.enemy, "stunned"));
    arena.run(0.5f);
    arena.system.add(*parseAbilityText(R"({"format": "mge-abilities", "effects": {
        "frozen": {"duration": 3, "modifiers": [{"attribute": "speed", "value": -4}]}, "stunned": {}}})"));
    arena.system.update(registry, 0.0f);
    const Abilities& abilities = registry.get<Abilities>(arena.enemy);
    REQUIRE(abilities.effects.size() == 1); // An instant one can't be on
    CHECK(abilities.effects[0].remaining == doctest::Approx(1.5f));
    CHECK(arena.value(arena.enemy, "speed") == 6.0f);
}

TEST_CASE("Effects: modifiers of an override and with a time of their own (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    AbilityLibrary library;
    EffectDef root;
    root.name = "root";
    root.duration = 2.0f;
    root.stacking = EffectStacking::Stack;
    root.modifiers = {{"speed", ModifierOp::Override, 3.0f, 0.1f}}; // The effect has the last word
    library.effects["root"] = root;
    arena.system.add(library);
    CHECK(arena.system.apply(registry, arena.enemy, "root", arena.hero));
    CHECK(arena.system.apply(registry, arena.enemy, "root", arena.enemy));
    CHECK(registry.get<Abilities>(arena.enemy).effects[0].source == arena.enemy); // The last one who did it
    CHECK(arena.value(arena.enemy, "speed") == 3.0f);                             // Not twice as much
    registry.get<Attributes>(arena.enemy).update(1.0f);
    CHECK(arena.value(arena.enemy, "speed") == 3.0f);
}

TEST_CASE("Abilities: a cast stops as soon as it can't go on (#514)") {
    Arena arena;
    Registry& registry = arena.registry;
    const auto cast = [&] {
        CHECK(arena.system.cast(registry, arena.hero, "fireball", arena.enemy) == AbilityCheck::Ok);
    };
    const auto stopped = [&] {
        arena.run(kDt);
        return registry.get<Abilities>(arena.hero).casting.empty();
    };
    cast();
    CHECK_FALSE(stopped());
    arena.system.apply(registry, arena.hero, "stunned");
    CHECK(stopped());
    arena.system.remove(registry, arena.hero, "stunned");
    cast();
    registry.destroy(arena.enemy);
    CHECK(stopped());
}

TEST_CASE("Abilities: a cast that can't be paid for in the end (#514)") {
    Arena arena;
    CHECK(arena.system.cast(arena.registry, arena.hero, "fireball", arena.enemy) == AbilityCheck::Ok);
    arena.run(0.2f);
    arena.registry.get<Attributes>(arena.hero).change("mana", -40.0f);
    arena.run(0.5f);
    CHECK(arena.count(Kind::Used) == 0);
    CHECK(arena.count(Kind::CastCancelled, "fireball") == 1);
    CHECK(arena.value(arena.hero, "mana") == 10.0f);
    CHECK(arena.value(arena.enemy, "health") == 100.0f);
}

TEST_CASE("Abilities: files load and reload (#514)") {
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / "mge_test_514_spells.abilities.json";
    const auto write = [&](const std::string& text) { std::ofstream(file) << text; };
    write(
        R"({"format": "mge-abilities", "effects": {"heal": {"changes": [{"attribute": "health", "by": 1}]}}})");
    AssetManager assets;
    registerAbilityLoader(assets);
    const Handle<AbilityLibrary> handle = assets.load<AbilityLibrary>(file);
    assets.finishAll();
    REQUIRE(handle.ready());
    Registry registry;
    AbilitySystem system;
    system.use(handle);
    CHECK(system.library().effects.empty());
    system.update(registry, kDt);
    REQUIRE(system.library().effect("heal"));
    CHECK(system.library().effect("heal")->changes[0].by == 1.0f);

    const auto touch = [&](int seconds) {
        std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) +
                                                   std::chrono::seconds(seconds));
        CHECK(assets.reloadChanged() == 1);
        assets.finishAll();
        system.update(registry, kDt);
    };
    write(
        R"({"format": "mge-abilities", "effects": {"heal": {"changes": [{"attribute": "health", "by": 2}]}}})");
    touch(5);
    CHECK(system.library().effect("heal")->changes[0].by == 2.0f);
    write(R"({"format": "mge-abilities", "effects": {"heal": {"change": 3}}})"); // A mistake: it stays
    touch(10);
    CHECK(system.library().effect("heal")->changes[0].by == 2.0f);
    std::filesystem::remove(file);
}

TEST_CASE("Abilities: mistakes in the data say where they are (#514)") {
    CHECK(errorsOf("{}").empty());
    CHECK_FALSE(parseAbilityText(R"({"format": "mge-shots"})").has_value());
    CHECK_FALSE(parseAbilityText(R"({"format": "mge-abilities", "version": 2})").has_value());
    std::vector<std::string> errors;
    CHECK_FALSE(parseAbilityText("{\n  oops", &errors).has_value());
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].find("line 2") != std::string::npos);

    const auto one = [](const std::string& effects, const std::string& abilities, const std::string& start) {
        CAPTURE(effects);
        CAPTURE(abilities);
        const std::vector<std::string> found = errorsOf(effects, abilities);
        REQUIRE(found.size() == 1);
        CHECK_MESSAGE(found[0].rfind(start, 0) == 0, found[0]);
    };
    one(R"([])", "{}", "/effects: expected an object");
    one(R"({"a": 1})", "{}", "/effects/a: expected an object");
    one(R"({"a": {"durationn": 1}})", "{}", "/effects/a/durationn: unknown member");
    one(R"({"a": {"duration": "long"}})", "{}", "/effects/a/duration: expected a number");
    one(R"({"a": {"duration": -1}})", "{}", "/effects/a/duration: it can't be negative");
    one(R"({"a": {"duration": 1, "permanent": true}})", "{}", "/effects/a/duration: it's \"permanent\"");
    one(R"({"a": {"permanent": 1}})", "{}", "/effects/a/permanent: expected true or false");
    one(R"({"a": {"tags": ["x"]}})", "{}", "/effects/a/tags: it needs a \"duration\"");
    one(R"({"a": {"duration": 1, "tags": "x"}})", "{}", "/effects/a/tags: expected a list");
    one(R"({"a": {"duration": 1, "tags": ["x", 1]}})", "{}", "/effects/a/tags/1: expected a name");
    one(R"({"a": {"duration": 1, "period": 1}})", "{}", "/effects/a/period: there are no");
    one(R"({"a": {"duration": 1, "period": 0.001, "changes": [{"attribute": "x", "by": 1}]}})", "{}",
        "/effects/a/period: expected 0.01");
    one(R"({"a": {"duration": 1, "stacking": "pile"}})", "{}",
        R"(/effects/a/stacking: expected one of "refresh", "stack", "separate", "ignore")");
    one(R"({"a": {"duration": 1, "maxStacks": 2}})", "{}", "/effects/a/maxStacks: only with");
    one(R"({"a": {"duration": 1, "stacking": "stack", "maxStacks": 1.5}})", "{}",
        "/effects/a/maxStacks: expected a whole number, 0 or more");
    one(R"({"a": {"changes": [{"by": 1}]}})", "{}", "/effects/a/changes/0: it needs an \"attribute\"");
    one(R"({"a": {"changes": [{"attribute": "x", "from": "y"}]}})", "{}", "/effects/a/changes/0: \"from\"");
    one(R"({"a": {"changes": [{"attribute": "x", "times": 1}]}})", "{}", "/effects/a/changes/0: \"from\"");
    one(R"({"a": {"duration": 1, "modifiers": [{"value": 1}]}})", "{}",
        "/effects/a/modifiers/0: it needs an \"attribute\"");
    one(R"({"a": {"duration": 1, "modifiers": [{"attribute": "x", "op": "plus", "value": 1}]}})", "{}",
        "/effects/a/modifiers/0/op: expected one of");
    one("{}", R"({"b": {"effects": ["a"]}})", "/abilities/b/effects/0: there is no effect \"a\"");
    one("{}", R"({"b": {"selfEffects": ["a"]}})", "/abilities/b/selfEffects/0: there is no effect");
    one("{}", R"({"b": {"costs": 5}})", "/abilities/b/costs: expected an object");
    one("{}", R"({"b": {"costs": {"mana": -5}}})", "/abilities/b/costs/mana: it can't be negative");
    one("{}", R"({"b": {"charges": 0, "cooldown": 1}})", "/abilities/b/charges: expected a whole number, 1");
    one("{}", R"({"b": {"charges": 2}})", "/abilities/b/charges: without a \"cooldown\"");
}

TEST_CASE("Abilities: saves keep what is going on (#514)") {
    Reflection reflection;
    registerCoreComponents(reflection);
    registerGameplayComponents(reflection);
    Arena arena;
    CHECK(arena.system.cast(arena.registry, arena.hero, "guard") == AbilityCheck::Ok);
    CHECK(arena.system.cast(arena.registry, arena.hero, "strike", arena.enemy) == AbilityCheck::Ok);
    CHECK(arena.system.apply(arena.registry, arena.enemy, "burning", arena.hero));
    CHECK(arena.system.apply(arena.registry, arena.enemy, "burning", arena.hero));
    CHECK(arena.system.cast(arena.registry, arena.hero, "fireball", arena.enemy) == AbilityCheck::Ok);
    arena.registry.get<Abilities>(arena.hero).addTag("boss");
    arena.run(0.25f);

    const json::ParseResult text = json::parse(json::write(saveScene(arena.registry, reflection)));
    REQUIRE(text);
    Arena loaded;
    loaded.registry.destroy(loaded.hero);
    loaded.registry.destroy(loaded.enemy);
    const SceneLoadResult result = loadScene(loaded.registry, reflection, *text.value);
    CHECK(result.warnings.empty());
    loaded.registry.each<Abilities>([&](Entity entity, Abilities& abilities) {
        (abilities.hasTag("boss") ? loaded.hero : loaded.enemy) = entity;
    });
    CHECK(loaded.registry.get<Abilities>(loaded.hero).castTarget == loaded.enemy);
    CHECK(loaded.registry.get<Abilities>(loaded.enemy).effects[0].source == loaded.hero);

    // They go on the same way
    for (int i = 0; i < 40; ++i) {
        arena.run(0.1f);
        loaded.run(0.1f);
        for (const char* name : {"health", "mana", "speed", "armor"}) {
            CHECK(arena.value(arena.hero, name) == loaded.value(loaded.hero, name));
            CHECK(arena.value(arena.enemy, name) == loaded.value(loaded.enemy, name));
        }
        CHECK(arena.system.check(arena.registry, arena.hero, "strike", arena.enemy) ==
              loaded.system.check(loaded.registry, loaded.hero, "strike", loaded.enemy));
    }
    CHECK(arena.value(arena.enemy, "health") < 60.0f);
    CHECK(loaded.registry.get<Attributes>(loaded.enemy).modifiers().empty());

    // By hand: only what matters
    Registry other;
    const Entity entity = other.create();
    const json::ParseResult byHand =
        json::parse(R"({"Abilities": {"known": [{"name": "strike"}], "tags": ["immune.fire"]}})");
    REQUIRE(byHand);
    CHECK(loadComponents(other, reflection, entity, *byHand.value).empty());
    CHECK(other.get<Abilities>(entity).find("strike"));
    CHECK(other.get<Abilities>(entity).castTarget.isNull());
}

TEST_CASE("Abilities: a broken save doesn't hang the game (#514)") {
    Arena arena;
    Abilities& abilities = arena.registry.get<Abilities>(arena.hero);
    abilities.grant("strike");
    abilities.find("strike")->used = 2'000'000'000;
    arena.system.apply(arena.registry, arena.hero, "burning");
    arena.system.update(arena.registry, 0.0f); // The data is new to it: it corrects what is on
    abilities.effects[0].untilNext = -1e30f;
    abilities.effects[0].period = 1e-30f;
    arena.system.update(arena.registry, kDt);
    CHECK(abilities.find("strike")->used == 0);
    CHECK(abilities.effects[0].untilNext > 0.0f);
}

TEST_CASE("Abilities: the systems, in the fixed step (#514)") {
    World world;
    EventBus events;
    AbilitySystem system(&events);
    system.use(*parseAbilityText(kSpells));
    addAbilitySystem(world, system);
    addAttributeSystem(world, &events);
    const Entity entity = world.registry().create();
    world.registry().add<Attributes>(entity).define({"health", 100.0f});
    CHECK(system.apply(world.registry(), entity, "burning"));
    int changes = 0;
    events.subscribe<AttributeChanged>([&](const AttributeChanged& change) {
        ++changes;
        CHECK(change.after == 95.0f);
    });
    for (int i = 0; i < 60; ++i) {
        CHECK(changes == 0);
        world.run(SystemPhase::Fixed, kDt);
        events.dispatch();
    }
    CHECK(changes == 1); // In the same step
}
