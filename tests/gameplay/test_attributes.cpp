#include <doctest/doctest.h>

#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>
#include <mge/gameplay/Attributes.h>
#include <mge/gameplay/GameplayReflection.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

// Attributes and modifiers (#513)

using namespace mge;

namespace {

    constexpr float kDt = 1.0f / 60.0f;

    Attributes hero() {
        Attributes stats;
        stats.define({"maxHealth", 100.0f});
        stats.define({"health", 100.0f, 0.0f, Attribute::kNoLimit, "maxHealth"});
        stats.define({"strength", 10.0f});
        return stats;
    }

    Reflection reflected() {
        Reflection reflection;
        registerCoreComponents(reflection);
        registerGameplayComponents(reflection);
        return reflection;
    }

} // namespace

TEST_CASE("Attributes: a value is its base without modifiers (#513)") {
    Attributes stats = hero();
    CHECK(stats.value("strength") == 10.0f);
    CHECK(stats.base("strength") == 10.0f);
    CHECK(stats.has("strength"));
    CHECK_FALSE(stats.has("luck"));
    CHECK(stats.value("luck") == 0.0f);
    CHECK(stats.value("luck", 7.0f) == 7.0f);
    CHECK(stats.base("luck", 7.0f) == 7.0f);
    CHECK(stats.find("luck") == -1);
    CHECK(stats.value(stats.find("strength")) == 10.0f);

    CHECK(stats.define({"strength", 12.0f})); // Again: it takes the place of the other
    CHECK(stats.attributes().size() == 3);
    CHECK(stats.value("strength") == 12.0f);
    CHECK(stats.remove("maxHealth"));
    CHECK_FALSE(stats.remove("maxHealth"));
    CHECK(stats.value("strength") == 12.0f);
    CHECK(stats.setBase("health", 500.0f)); // Nothing limits it now
    CHECK(stats.value("health") == 500.0f);
}

TEST_CASE("Attributes: the order is add, percent, multiply, override, limits (#513)") {
    const std::vector<AttributeModifier> all{
        {"strength", ModifierOp::Add, 5.0f},      {"strength", ModifierOp::Add, 1.0f},
        {"strength", ModifierOp::Percent, 0.25f}, {"strength", ModifierOp::Percent, 0.25f},
        {"strength", ModifierOp::Multiply, 2.0f}, {"strength", ModifierOp::Multiply, 1.5f}};
    // (10 + 6) * (1 + 0.5) * 3, in whatever order they come
    std::vector<int> order{0, 1, 2, 3, 4, 5};
    do {
        Attributes stats = hero();
        for (const int i : order) {
            stats.addModifier(all[static_cast<std::size_t>(i)]);
        }
        REQUIRE(stats.value("strength") == 72.0f);
        REQUIRE(stats.base("strength") == 10.0f);
        REQUIRE(stats.value("maxHealth") == 100.0f);
    } while (std::next_permutation(order.begin(), order.end()));

    Attributes stats = hero();
    for (const AttributeModifier& modifier : all) {
        stats.addModifier(modifier);
    }
    // An override replaces it, and the limits still count
    stats.addModifier({"strength", ModifierOp::Override, 30.0f});
    CHECK(stats.value("strength") == 30.0f);
    stats.define({"strength", 10.0f, 0.0f, 20.0f});
    CHECK(stats.value("strength") == 20.0f);
    stats.define({"strength", 10.0f, 40.0f, 50.0f});
    CHECK(stats.value("strength") == 40.0f);
    stats.define({"strength", 10.0f, 40.0f, 30.0f}); // Upside down: the minimum wins
    CHECK(stats.value("strength") == 40.0f);
}

TEST_CASE("Attributes: percentages add up, but never to less than nothing (#513)") {
    Attributes stats = hero();
    stats.addModifier({"strength", ModifierOp::Percent, -0.7f});
    CHECK(stats.value("strength") == doctest::Approx(3.0f));
    stats.addModifier({"strength", ModifierOp::Percent, -0.7f});
    CHECK(stats.value("strength") == 0.0f);
}

TEST_CASE("Attributes: of several overrides the one with the highest priority wins, then the last (#513)") {
    Attributes stats = hero();
    const auto replace = [&](float value, int priority) {
        AttributeModifier modifier{"strength", ModifierOp::Override, value};
        modifier.priority = priority;
        return stats.addModifier(modifier);
    };
    const ModifierId low = replace(1.0f, -1);
    CHECK(stats.value("strength") == 1.0f);
    const ModifierId first = replace(2.0f, 3);
    const ModifierId second = replace(3.0f, 3);
    replace(4.0f, 0);
    CHECK(stats.value("strength") == 3.0f);
    stats.removeModifier(second);
    CHECK(stats.value("strength") == 2.0f);
    stats.removeModifier(first);
    CHECK(stats.value("strength") == 4.0f);
    CHECK(stats.removeModifier(low));
    CHECK_FALSE(stats.removeModifier(low));
    CHECK(stats.modifiers().size() == 1);
}

TEST_CASE("Attributes: damage and healing stay within the limits (#513)") {
    Attributes stats = hero();
    CHECK(stats.change("health", -30.0f) == -30.0f);
    CHECK(stats.value("health") == 70.0f);
    CHECK(stats.change("health", 50.0f) == 30.0f); // No room for more
    CHECK(stats.value("health") == 100.0f);
    CHECK(stats.change("health", -130.0f) == -100.0f);
    CHECK(stats.value("health") == 0.0f);
    CHECK(stats.change("luck", 1.0f) == 0.0f);
    CHECK(stats.setBase("health", 1000.0f));
    CHECK(stats.base("health") == 100.0f);
    CHECK_FALSE(stats.setBase("luck", 1.0f));

    // The limit goes up, and what one has doesn't
    const ModifierId ring = stats.addModifier({"maxHealth", ModifierOp::Add, 50.0f});
    CHECK(stats.value("maxHealth") == 150.0f);
    CHECK(stats.value("health") == 100.0f);
    stats.change("health", 40.0f);
    CHECK(stats.value("health") == 140.0f);
    // It goes down, and takes it along. Damage starts from there.
    stats.removeModifier(ring);
    CHECK(stats.value("health") == 100.0f);
    CHECK(stats.change("health", -10.0f) == -10.0f);
    CHECK(stats.value("health") == 90.0f);
}

TEST_CASE("Attributes: a limit can have its own limit, and going round in circles does no harm (#513)") {
    Attributes stats;
    stats.define({"a", 10.0f, 0.0f, Attribute::kNoLimit, "b"});
    CHECK(stats.value("a") == 10.0f); // There is no b yet
    stats.define({"b", 8.0f, 0.0f, Attribute::kNoLimit, "c"});
    stats.define({"c", 6.0f});
    CHECK(stats.value("a") == 6.0f);
    stats.define({"c", 7.0f, 0.0f, Attribute::kNoLimit, "a"});
    CHECK(stats.value("a") == 7.0f);
    stats.define({"c", 7.0f, 0.0f, Attribute::kNoLimit, "c"});
    CHECK(stats.value("a") == 7.0f);
}

TEST_CASE("Attributes: a modifier lasts as long as it says (#513)") {
    for (const float rate : {30.0f, 60.0f, 144.0f}) {
        for (const float seconds : {0.5f, 1.0f, 10.0f}) {
            CAPTURE(rate);
            CAPTURE(seconds);
            Attributes stats = hero();
            stats.addModifier({"strength", ModifierOp::Add, 5.0f, seconds, "potion"});
            stats.addModifier({"strength", ModifierOp::Add, 1.0f, 0.0f, "ring"});
            int steps = 0;
            while (stats.value("strength") == 16.0f && steps < 10000) {
                stats.update(1.0f / rate);
                ++steps;
            }
            CHECK(steps == static_cast<int>(std::lround(seconds * rate)));
            CHECK(stats.value("strength") == 11.0f);
            CHECK(stats.modifiers().size() == 1);
        }
    }
}

TEST_CASE("Attributes: no time, or time that goes back, changes nothing (#513)") {
    Attributes stats = hero();
    const ModifierId id = stats.addModifier({"strength", ModifierOp::Add, 5.0f, 1.0f});
    stats.update(0.0f);
    stats.update(-1.0f);
    CHECK(stats.modifier(id)->remaining == 1.0f);
}

TEST_CASE("Attributes: modifiers are changed and removed by id or by where they come from (#513)") {
    Attributes stats = hero();
    const ModifierId blade = stats.addModifier({"strength", ModifierOp::Add, 5.0f, 0.0f, "sword"});
    stats.addModifier({"maxHealth", ModifierOp::Percent, 0.1f, 0.0f, "sword"});
    const ModifierId potion = stats.addModifier({"strength", ModifierOp::Add, 2.0f, 1.0f, "potion"});
    CHECK(blade != kInvalidModifier);
    CHECK(potion != blade);
    CHECK(stats.modifier(blade)->source == "sword");
    CHECK(stats.modifier(99) == nullptr);
    CHECK(stats.value("strength") == 17.0f);

    stats.update(0.6f);
    CHECK(stats.updateModifier(potion, 4.0f, 1.0f)); // Another sip
    CHECK(stats.value("strength") == 19.0f);
    stats.update(0.6f);
    CHECK(stats.value("strength") == 19.0f);
    CHECK(stats.modifier(potion)->duration == 1.0f);
    CHECK(stats.updateModifier(potion, 4.0f, 0.0f)); // From now on for good
    stats.update(100.0f);
    CHECK(stats.value("strength") == 19.0f);
    CHECK(stats.updateModifier(potion, 4.0f, 3.0f));
    CHECK(stats.modifier(potion)->duration == 3.0f);
    CHECK_FALSE(stats.updateModifier(99, 1.0f, 1.0f));
    CHECK_FALSE(stats.updateModifier(potion, 1.0f, -1.0f));
    CHECK_FALSE(stats.updateModifier(potion, std::nanf(""), 1.0f));
    CHECK(stats.value("strength") == 19.0f);

    CHECK(stats.removeModifiers("sword") == 2);
    CHECK(stats.removeModifiers("sword") == 0);
    CHECK(stats.value("strength") == 14.0f);
    CHECK(stats.value("maxHealth") == 100.0f);
    // An id isn't used again
    CHECK(stats.addModifier({"strength", ModifierOp::Add, 1.0f}) == potion + 1);
}

TEST_CASE("Attributes: what makes no sense is refused (#513)") {
    const float nan = std::nanf("");
    const float inf = std::numeric_limits<float>::infinity();
    Attributes stats = hero();
    CHECK_FALSE(stats.define({"", 1.0f}));
    CHECK_FALSE(stats.define({"luck", nan}));
    CHECK_FALSE(stats.define({"luck", 1.0f, nan}));
    CHECK_FALSE(stats.define({"luck", 1.0f, 0.0f, nan}));
    CHECK_FALSE(stats.setBase("strength", inf));
    CHECK(stats.change("strength", nan) == 0.0f);
    CHECK(stats.addModifier({"", ModifierOp::Add, 1.0f}) == kInvalidModifier);
    CHECK(stats.addModifier({"strength", ModifierOp::Add, nan}) == kInvalidModifier);
    CHECK(stats.addModifier({"strength", ModifierOp::Add, 1.0f, -1.0f}) == kInvalidModifier);
    CHECK(stats.addModifier({"strength", ModifierOp::Add, 1.0f, inf}) == kInvalidModifier);
    CHECK(stats.modifiers().empty());
    CHECK(stats.value("strength") == 10.0f);
    // More than there are numbers for, times nothing
    for (const float value : {3e38f, 3e38f, 0.0f}) {
        stats.addModifier({"strength", ModifierOp::Multiply, value});
    }
    CHECK(stats.value("strength") == 0.0f);
}

TEST_CASE("Attributes: a modifier waits for its attribute (#513)") {
    Attributes stats;
    CHECK(stats.addModifier({"mana", ModifierOp::Add, 5.0f}) != kInvalidModifier);
    CHECK(stats.value("mana") == 0.0f);
    stats.define({"mana", 10.0f});
    CHECK(stats.value("mana") == 15.0f);
}

TEST_CASE("Attributes: a copy stands on its own (#513)") {
    Attributes stats = hero();
    stats.addModifier({"strength", ModifierOp::Override, 50.0f});
    Attributes copy = stats;
    stats = Attributes{};
    CHECK(copy.setBase("strength", 3.0f));
    CHECK(copy.value("strength") == 50.0f);
    CHECK(copy.change("strength", 1.0f) == 1.0f);
}

TEST_CASE("Attributes: the system tells what changed, once (#513)") {
    World world;
    EventBus events;
    std::vector<AttributeChanged> seen;
    events.subscribe<AttributeChanged>([&](const AttributeChanged& e) { seen.push_back(e); });
    addAttributeSystem(world, &events);
    const Entity entity = world.registry().create();
    world.registry().add<Attributes>(entity, hero());
    const auto step = [&](float dt = kDt) {
        seen.clear();
        world.run(SystemPhase::Fixed, dt);
        events.dispatch();
    };
    const auto stats = [&]() -> Attributes& { return world.registry().get<Attributes>(entity); };
    step();
    CHECK(seen.empty()); // New ones are no change

    stats().change("health", -10.0f);
    stats().change("health", -10.0f);
    stats().addModifier({"strength", ModifierOp::Add, 5.0f, 0.1f});
    step();
    REQUIRE(seen.size() == 2);
    CHECK(seen[0].entity == entity);
    CHECK(seen[0].attribute == "health");
    CHECK(seen[0].before == 100.0f);
    CHECK(seen[0].after == 80.0f);
    CHECK(seen[1].attribute == "strength");
    CHECK(seen[1].after == 15.0f);
    step();
    CHECK(seen.empty());
    step(0.1f); // The modifier is over
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].before == 15.0f);
    CHECK(seen[0].after == 10.0f);

    // There and back is no change, nor is one that is defined now
    stats().change("health", -10.0f);
    stats().change("health", 10.0f);
    stats().define({"luck", 3.0f});
    step();
    CHECK(seen.empty());
    // One limit takes another along
    stats().addModifier({"maxHealth", ModifierOp::Multiply, 0.5f});
    step();
    REQUIRE(seen.size() == 2);
    CHECK(seen[0].attribute == "maxHealth");
    CHECK(seen[1].attribute == "health");
    CHECK(seen[1].after == 50.0f);
    // Without the first of them, the others keep what is known of them
    stats().remove("maxHealth");
    stats().change("health", -10.0f);
    step();
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].attribute == "health");
    CHECK(seen[0].before == 50.0f);
    CHECK(seen[0].after == 70.0f);
}

TEST_CASE("Attributes: saves keep all of it (#513)") {
    const Reflection reflection = reflected();
    Registry registry;
    Attributes& stats = registry.add<Attributes>(registry.create(), hero());
    stats.define({"luck", 0.1f, -1.0f, 1.0f});
    stats.change("health", -33.3f);
    stats.addModifier({"strength", ModifierOp::Add, 0.3f, 0.0f, "sword"});
    const ModifierId potion = stats.addModifier({"strength", ModifierOp::Percent, 0.2f, 10.0f, "potion"});
    AttributeModifier curse{"luck", ModifierOp::Override, -0.5f};
    curse.priority = 2;
    stats.addModifier(curse);
    stats.addModifier({"luck", ModifierOp::Multiply, 3.0f});
    stats.removeModifier(stats.addModifier({"luck", ModifierOp::Multiply, 4.0f})); // The last id is gone
    stats.update(1.0f);

    // Through text, as in a file
    const json::ParseResult parsed = json::parse(json::write(saveScene(registry, reflection)));
    REQUIRE(parsed.value);
    Registry other;
    const SceneLoadResult loaded = loadScene(other, reflection, *parsed.value);
    CHECK(loaded.warnings.empty());
    REQUIRE(loaded.entities.size() == 1);
    Attributes& back = other.get<Attributes>(loaded.entities[0]);
    REQUIRE(back.attributes().size() == stats.attributes().size());
    for (std::size_t i = 0; i < stats.attributes().size(); ++i) {
        const Attribute& a = stats.attributes()[i];
        const Attribute& b = back.attributes()[i];
        CHECK(a.name == b.name);
        CHECK(a.base == b.base);
        CHECK(a.min == b.min);
        CHECK(a.max == b.max);
        CHECK(a.maxFrom == b.maxFrom);
        CHECK(stats.value(static_cast<int>(i)) == back.value(static_cast<int>(i)));
    }
    REQUIRE(back.modifiers().size() == stats.modifiers().size());
    for (std::size_t i = 0; i < stats.modifiers().size(); ++i) {
        const AttributeModifier& a = stats.modifiers()[i];
        const AttributeModifier& b = back.modifiers()[i];
        CHECK(a.attribute == b.attribute);
        CHECK(a.op == b.op);
        CHECK(a.value == b.value);
        CHECK(a.duration == b.duration);
        CHECK(a.remaining == b.remaining);
        CHECK(a.source == b.source);
        CHECK(a.priority == b.priority);
        CHECK(a.id == b.id);
    }
    CHECK(back.modifier(potion)->remaining == 9.0f);
    CHECK(back.lastModifier() == stats.lastModifier());
    CHECK(json::write(saveScene(other, reflection)) == json::write(saveScene(registry, reflection)));

    // What was loaded is no change
    int changes = 0;
    back.reportChanges([&](const Attribute&, float, float) { ++changes; });
    CHECK(changes == 0);
    back.change("health", -1.0f);
    back.reportChanges([&](const Attribute&, float, float) { ++changes; });
    CHECK(changes == 1);
}

TEST_CASE("Attributes: a scene written by hand (#513)") {
    const Reflection reflection = reflected();
    const auto load = [&](const std::string& text, std::size_t warnings) {
        const json::ParseResult parsed = json::parse(
            R"({"format": "mge-scene", "version": 1, "entities": [{"id": 0, "components": {"Attributes": )" +
            text + "}}]}");
        REQUIRE(parsed.value);
        Registry registry;
        const SceneLoadResult loaded = loadScene(registry, reflection, *parsed.value);
        CHECK(loaded.warnings.size() == warnings);
        REQUIRE(loaded.entities.size() == 1);
        return registry.get<Attributes>(loaded.entities[0]);
    };
    Attributes stats = load(R"({"attributes": [{"name": "maxHealth", "base": 100},
                                               {"name": "health", "base": 120, "min": 0, "maxFrom": "maxHealth"}],
                                "modifiers": [{"attribute": "maxHealth", "op": "percent", "value": 0.1,
                                               "duration": 10, "source": "potion"},
                                              {"attribute": "maxHealth", "value": 5},
                                              {"attribute": "maxHealth", "value": 5, "id": 1}]})",
                            0);
    CHECK(stats.value("maxHealth") == doctest::Approx(121.0f));
    CHECK(stats.value("health") == 120.0f);
    REQUIRE(stats.modifiers().size() == 3);
    CHECK(stats.modifiers()[0].remaining == 10.0f);
    CHECK(stats.modifiers()[0].id != stats.modifiers()[1].id);
    CHECK(stats.modifiers()[1].id != stats.modifiers()[2].id);
    CHECK(stats.modifiers()[0].id != stats.modifiers()[2].id);
    stats.update(10.0f);
    CHECK(stats.value("maxHealth") == 110.0f);

    // The same id twice, and none
    stats = load(
        R"({"modifiers": [{"attribute": "a", "id": 5}, {"attribute": "a", "id": 5}, {"attribute": "a"}]})",
        0);
    REQUIRE(stats.modifiers().size() == 3);
    CHECK(stats.modifiers()[0].id == 5);
    CHECK(stats.modifiers()[1].id == 6);
    CHECK(stats.modifiers()[2].id == 7);

    // Over one that is there: loading is no change
    stats = hero();
    stats.reportChanges([](const Attribute&, float, float) {});
    AttributeModifier modifier{"strength", ModifierOp::Add, 5.0f};
    stats.restoreModifiers({modifier});
    CHECK(stats.value("strength") == 15.0f);
    int changes = 0;
    stats.reportChanges([&](const Attribute&, float, float) { ++changes; });
    CHECK(changes == 0);

    // An operation that doesn't exist, and a modifier without an attribute
    stats = load(R"({"modifiers": [{"attribute": "maxHealth", "op": "plus", "value": 1}]})", 1);
    CHECK(stats.modifiers().empty());
    stats = load(R"({"modifiers": [{"value": 1}]})", 0);
    CHECK(stats.modifiers().empty());
}
