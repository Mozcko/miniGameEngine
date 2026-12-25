// The spells (#514) and the loot (#515) of examples/spell_arena, as its JSON files say
#include <SpellData.h>
#include <examples/spell_arena/SpellArena.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using mge::AbilityCheck;
using mge::Entity;
using spell_arena::Body;
using spell_arena::Game;
using spell_arena::Input;
using spell_arena::Kind;

namespace {
    constexpr float kStep = 1.0f / 60.0f;

    void learn(Game& game) {
        std::vector<std::string> errors;
        const auto spells = mge::parseAbilityText(spell_arena::kSpellData, &errors);
        CHECK(errors.empty());
        REQUIRE(spells);
        game.magic().use(*spells);
        const auto items = mge::parseItemText(spell_arena::kItemData, &errors);
        CHECK(errors.empty());
        REQUIRE(items);
        game.items().use(*items);
    }

    // The first step brings the first wave. Those that aren't needed go away
    Entity loneImp(Game& game, glm::vec2 fromTheMage) {
        learn(game);
        game.step({}, kStep);
        std::vector<Entity> imps;
        game.registry().each<Body>([&](Entity entity, const Body& body) {
            if (body.kind == Kind::Imp) imps.push_back(entity);
        });
        REQUIRE(imps.size() == 4);
        for (std::size_t i = 1; i < imps.size(); ++i) {
            game.registry().destroy(imps[i]);
        }
        game.registry().get<Body>(imps[0]).position =
            game.registry().get<Body>(game.mage()).position + fromTheMage;
        return imps[0];
    }

    void run(Game& game, float seconds, Input input = {}) {
        for (int i = 0; i < static_cast<int>(seconds / kStep + 0.5f); ++i) {
            game.step(input, kStep);
            input.spell.reset();
        }
    }

    Input cast(int spell) {
        Input input;
        input.spell = spell;
        return input;
    }

    const mge::Abilities& stateOf(Game& game, Entity entity) {
        return game.registry().get<mge::Abilities>(entity);
    }
} // namespace

TEST_CASE("a bolt flies, hits and burns") {
    Game game;
    const Entity imp = loneImp(game, {6.0f, 0.0f});
    run(game, 0.1f, cast(0));
    CHECK(game.bolts().size() == 1);
    CHECK(game.value(imp, "health") == 18.0f);
    CHECK(game.value(game.mage(), "mana") == doctest::Approx(94.0f));
    run(game, 0.3f);
    CHECK(game.bolts().empty());
    CHECK(stateOf(game, imp).hasTag("status.burning"));
    CHECK(game.value(imp, "health") == doctest::Approx(8.0f)); // 4 + the 6 of the mage's power
    run(game, 0.6f);
    CHECK(game.value(imp, "health") == doctest::Approx(6.5f));
}

TEST_CASE("nova freezes those around, who can't claw then, and puts out their fire") {
    Game game;
    const Entity imp = loneImp(game, {3.0f, 0.0f});
    game.magic().apply(game.registry(), imp, "burning", game.mage());
    game.step(cast(1), kStep);
    CHECK(stateOf(game, game.mage()).casting == "nova");
    run(game, 0.4f);
    CHECK(stateOf(game, imp).hasTag("status.frozen"));
    CHECK_FALSE(stateOf(game, imp).hasTag("status.burning"));
    CHECK(game.value(imp, "speed") == doctest::Approx(3.4f * 0.25f));
    CHECK(game.magic().check(game.registry(), imp, "claw", game.mage()) == AbilityCheck::Tags);
    run(game, 3.1f);
    CHECK_FALSE(stateOf(game, imp).hasTag("status.frozen"));
    CHECK(game.value(imp, "speed") == doctest::Approx(3.4f));
}

TEST_CASE("the ward stops claws while it lasts") {
    Game game;
    loneImp(game, {1.2f, 0.0f});
    run(game, 2.0f, cast(2));
    CHECK(game.value(game.mage(), "health") == 100.0f);
    run(game, 2.0f);
    CHECK(game.value(game.mage(), "health") < 100.0f);
}

TEST_CASE("mending takes standing still, and has two charges") {
    Game game;
    loneImp(game, {15.0f, 0.0f});
    game.registry().get<mge::Attributes>(game.mage()).change("health", -60.0f);
    const auto charges = [&] { return game.magic().status(game.registry(), game.mage(), "mend").charges; };
    CHECK(charges() == 2);

    game.step(cast(3), kStep);
    Input walk;
    walk.move = {-1.0f, 0.0f};
    game.step(walk, kStep);
    CHECK(stateOf(game, game.mage()).casting.empty());
    CHECK(charges() == 2); // Nothing lost

    run(game, 1.2f, cast(3));
    CHECK(charges() == 1);
    CHECK(stateOf(game, game.mage()).hasTag("status.mending"));
    CHECK(game.value(game.mage(), "health") > 40.0f);
}

TEST_CASE("a refused spell says why") {
    Game game;
    loneImp(game, {15.0f, 0.0f});
    game.step(cast(2), kStep);
    game.takeEvents();
    game.step(cast(2), kStep);
    const std::vector<spell_arena::Event> events = game.takeEvents();
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == spell_arena::Event::Kind::Refused);
    CHECK(events[0].reason == AbilityCheck::Cooldown);
}

TEST_CASE("every item changes something, and has what it takes to be drawn") {
    Game game;
    loneImp(game, {15.0f, 0.0f});
    for (const auto& entry : game.items().library().items) {
        const mge::ItemDef& item = entry.second;
        INFO(item.name);
        CHECK_FALSE(item.data["shape"].asString().empty());
        CHECK(item.data["color"].size() == 3);
        CHECK(item.modifiers.size() + item.useEffects.size() > 0);
        for (const mge::AttributeModifier& modifier : item.modifiers) {
            CHECK(game.registry().get<mge::Attributes>(game.mage()).has(modifier.attribute));
        }
        for (const std::string& effect : item.useEffects) {
            CHECK(game.magic().library().effect(effect));
        }
    }
}

TEST_CASE("the mage drinks, wears, drops and picks up") {
    Game game;
    loneImp(game, {15.0f, 0.0f});
    game.pack();
    const mge::Inventory& bag = game.registry().get<mge::Inventory>(game.mage());
    CHECK(bag.count("red_potion") == 2);
    CHECK_FALSE(game.use(-1));
    CHECK_FALSE(game.use(5)); // Nothing there

    game.registry().get<mge::Attributes>(game.mage()).change("health", -60.0f);
    Input drink;
    drink.drink = "red_potion";
    game.step(drink, kStep);
    CHECK(game.value(game.mage(), "health") == doctest::Approx(75.0f));
    CHECK(bag.count("red_potion") == 1);
    CHECK(game.use(0)); // The other one, from the bag
    CHECK(game.value(game.mage(), "health") == 100.0f);
    game.step(drink, kStep); // None left: nothing happens

    CHECK(game.use(2));
    CHECK(bag.slots[spell_arena::kBagSlots].item == "oak_staff");
    CHECK(game.value(game.mage(), "power") == 9.0f);
    CHECK(game.use(spell_arena::kBagSlots)); // Off again
    CHECK(game.value(game.mage(), "power") == 6.0f);

    // Dropped in a corner, it stays on the field and out of reach
    game.registry().get<Body>(game.mage()).position = {0.5f, 0.5f};
    game.registry().get<Body>(game.mage()).facing = {-1.0f, 0.0f};
    const int blue = bag.slots[0].item == "blue_potion" ? 0 : 1;
    game.drop(blue);
    game.drop(blue); // Nothing there
    REQUIRE(game.loot().size() == 1);
    CHECK(game.loot()[0].item == "blue_potion");
    CHECK(game.loot()[0].position.x > 0.0f);
    CHECK(game.loot()[0].position.y > 0.0f);
    game.takeEvents();
    game.step({}, kStep);
    REQUIRE(game.loot().size() == 1);
    game.registry().get<Body>(game.mage()).position = game.loot()[0].position;
    game.step({}, kStep);
    CHECK(game.loot().empty());
    CHECK(bag.count("blue_potion") == 1);
    const std::vector<spell_arena::Event> events = game.takeEvents();
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == spell_arena::Event::Kind::Found);
    CHECK(events[0].item == "blue_potion");
}

TEST_CASE("ogres leave something to wear, which stays on the floor when the bag is full") {
    Game game;
    learn(game);
    const auto setHealth = [&](Kind kind, float health) {
        game.registry().each<Body, mge::Attributes>([&](Entity, const Body& body, mge::Attributes& stats) {
            if (body.kind == kind) stats.setBase("health", health);
        });
    };
    const auto ogre = [&] {
        Entity found;
        game.registry().each<Body>([&](Entity entity, const Body& body) {
            if (body.kind == Kind::Ogre) found = entity;
        });
        return found;
    };
    for (int i = 0; i < 10 && game.wave() < 3; ++i) { // The first one is in the third wave
        setHealth(Kind::Imp, 0.0f);
        game.step({}, kStep);
    }
    REQUIRE(game.registry().valid(ogre()));
    game.items().give(game.registry(), game.mage(), "oak_staff", spell_arena::kBagSlots);
    game.registry().get<Body>(ogre()).position = game.registry().get<Body>(game.mage()).position;
    setHealth(Kind::Ogre, 0.0f);
    const std::size_t before = game.loot().size();
    game.step({}, kStep);
    REQUIRE(game.loot().size() == before + 1);
    const mge::ItemDef* item = game.items().library().item(game.loot().back().item);
    REQUIRE(item);
    CHECK_FALSE(item->modifiers.empty());
}

TEST_CASE("the autopilot survives two waves, the same way every time") {
    const auto play = [] {
        Game game(7);
        learn(game);
        game.pack();
        for (int i = 0; i < 60 * 60 && game.wave() < 3 && !game.over(); ++i) {
            game.step(game.autopilot(), kStep);
        }
        CHECK(game.wave() == 3);
        CHECK(game.kills() == 10);
        return game.value(game.mage(), "health");
    };
    const float health = play();
    CHECK(health > 0.0f);
    CHECK(play() == health);
}
