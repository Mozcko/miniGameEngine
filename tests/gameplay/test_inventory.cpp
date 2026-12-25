#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>
#include <mge/gameplay/Abilities.h>
#include <mge/gameplay/GameplayReflection.h>
#include <mge/gameplay/Inventory.h>
#include <mge/gameplay/InventoryUi.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Items, inventories and equipment (#515)

using namespace mge;
using Kind = ItemEvent::Kind;

namespace {

    const char* const kItems = R"({
        "format": "mge-items", "version": 1,
        "items": {
            "potion": {"title": "Healing potion", "description": "It heals", "tags": ["potion"],
                       "maxStack": 5, "weight": 0.5, "use": {"effects": ["mending", "warm"]}},
            "salve": {"use": {"effects": ["mending"], "consumed": false}},
            "arrow": {"tags": ["ammo.arrow"], "maxStack": 20, "weight": 0.1},
            "sword": {"title": "Iron sword", "tags": ["weapon.sword"], "weight": 3,
                      "equip": {"modifiers": [{"attribute": "power", "value": 5},
                                              {"attribute": "speed", "op": "percent", "value": -0.1}]},
                      "data": {"price": 120}},
            "axe": {"tags": ["weapon.axe"], "weight": 4,
                    "equip": {"modifiers": [{"attribute": "power", "value": 7}]}},
            "helmet": {"tags": ["armor.head"], "equip": {"modifiers": [{"attribute": "armor", "value": 2}]}},
            "rock": {"maxStack": 3}
        }
    })";

    // A hero with 6 slots, a hand (6), a head (7) and another hand (8); a chest with 4 slots
    struct Camp {
        Registry registry;
        EventBus events;
        ItemSystem items{&events};
        AbilitySystem magic{&events};
        std::vector<ItemEvent> seen;
        Entity hero;
        Entity chest;

        Camp() {
            std::vector<std::string> errors;
            const auto library = parseItemText(kItems, &errors);
            CHECK(errors.empty());
            REQUIRE(library.has_value());
            items.use(*library);
            magic.use(*parseAbilityText(R"({"format": "mge-abilities", "effects": {
                "mending": {"changes": [{"attribute": "health", "by": 10}], "blockedBy": ["cursed"]},
                "warm": {"duration": 1, "blockedBy": ["cursed"]}}})"));
            events.subscribe<ItemEvent>([this](const ItemEvent& event) { seen.push_back(event); });

            hero = registry.create();
            Attributes& stats = registry.add<Attributes>(hero);
            stats.define({"health", 50.0f, 0.0f, 100.0f});
            stats.define({"power", 10.0f});
            stats.define({"speed", 10.0f});
            stats.define({"armor", 0.0f});
            Inventory& bag = registry.add<Inventory>(hero);
            CHECK(bag.addSlots(6) == 0);
            CHECK(bag.addEquipment("hand", "weapon") == 6);
            CHECK(bag.addEquipment("head", "armor.head") == 7);
            CHECK(bag.addEquipment("off hand", "weapon") == 8);
            chest = registry.create();
            registry.add<Inventory>(chest).addSlots(4);
        }
        Inventory& bag() { return registry.get<Inventory>(hero); }
        float value(const char* name) { return registry.get<Attributes>(hero).value(name); }
        // "potion 5" or ""
        std::string at(Entity entity, int slot) {
            const InventorySlot& s = registry.get<Inventory>(entity).slots[static_cast<std::size_t>(slot)];
            return s.empty() ? "" : s.item + " " + std::to_string(s.count);
        }
        std::string at(int slot) { return at(hero, slot); }
        // "Added potion 3 @0" for each since the last call
        std::vector<std::string> told() {
            events.dispatch();
            std::vector<std::string> all;
            const char* const names[] = {"Added", "Removed", "Equipped", "Unequipped", "Used"};
            for (const ItemEvent& event : seen) {
                all.push_back(std::string(names[static_cast<std::size_t>(event.kind)]) +
                              (event.entity == chest ? " (chest) " : " ") + event.item + " " +
                              std::to_string(event.count) + " @" + std::to_string(event.slot));
            }
            seen.clear();
            return all;
        }
    };
    using Told = std::vector<std::string>;

    std::vector<std::string> errorsOf(const std::string& item) {
        std::vector<std::string> errors;
        const auto library =
            parseItemText(R"({"format": "mge-items", "items": {"x": )" + item + "}}", &errors);
        CHECK(library.has_value() == errors.empty());
        return errors;
    }

} // namespace

TEST_CASE("Items: giving and taking (#515)") {
    Camp camp;
    CHECK(camp.items.give(camp.registry, camp.hero, "potion", 3) == 3);
    CHECK(camp.items.give(camp.registry, camp.hero, "sword") == 1);
    CHECK(camp.items.give(camp.registry, camp.hero, "potion", 9) == 9); // First onto the 3 that there are
    CHECK(camp.at(0) == "potion 5");
    CHECK(camp.at(1) == "sword 1");
    CHECK(camp.at(2) == "potion 5");
    CHECK(camp.at(3) == "potion 2");
    CHECK(camp.bag().count("potion") == 12);
    CHECK(camp.told() == Told{"Added potion 3 @0", "Added sword 1 @1", "Added potion 9 @0"});

    CHECK(camp.items.roomFor(camp.registry, camp.hero, "potion") == 13);
    CHECK(camp.items.roomFor(camp.registry, camp.hero, "sword") == 2); // Not in the hand
    CHECK(camp.items.give(camp.registry, camp.hero, "sword", 5) == 2);
    CHECK(camp.items.give(camp.registry, camp.hero, "sword", 5) == 0);
    CHECK(camp.at(6).empty());
    CHECK(camp.told() == Told{"Added sword 2 @4"});

    CHECK(camp.items.take(camp.registry, camp.hero, "potion", 4) == 4); // The last ones first
    CHECK(camp.at(3).empty());
    CHECK(camp.at(2) == "potion 3");
    CHECK(camp.told() == Told{"Removed potion 2 @3", "Removed potion 2 @2"});
    CHECK(camp.items.take(camp.registry, camp.hero, "potion", 100) == 8);
    CHECK(camp.bag().count("potion") == 0);
    CHECK(camp.items.take(camp.registry, camp.hero, "potion") == 0);
    CHECK(camp.items.take(camp.registry, camp.hero, "sword", -1) == 0);
    CHECK(camp.items.take(camp.registry, camp.hero, "sword", 0) == 0);

    camp.told();
    CHECK(camp.items.give(camp.registry, camp.hero, "potion", 0) == 0);
    CHECK(camp.items.give(camp.registry, camp.hero, "potion", -3) == 0);
    CHECK(camp.items.give(camp.registry, camp.hero, "unicorn") == 0);
    CHECK(camp.items.give(camp.registry, kNullEntity, "potion") == 0);
    CHECK(camp.items.give(camp.registry, camp.registry.create(), "potion") == 0);
    CHECK(camp.items.discard(camp.registry, camp.hero, 0) == 0);
    CHECK(camp.items.discard(camp.registry, camp.hero, -1) == 0);
    CHECK(camp.items.discard(camp.registry, camp.hero, 9) == 0);
    CHECK(camp.told().empty());
    CHECK(camp.items.discard(camp.registry, camp.hero, 1, 1) == 1);
    CHECK(camp.told() == Told{"Removed sword 1 @1"});
}

TEST_CASE("Items: moving, joining, swapping and splitting (#515)") {
    Camp camp;
    camp.items.give(camp.registry, camp.hero, "potion", 8); // 5, 3
    camp.items.give(camp.registry, camp.hero, "rock", 2);
    camp.told();
    const auto move = [&](int from, int to, int count = ItemSystem::kAll) {
        return camp.items.move(camp.registry, camp.hero, from, to, count);
    };
    CHECK(move(0, 4) == 5);
    CHECK(camp.at(0).empty());
    CHECK(camp.at(4) == "potion 5");
    CHECK(move(4, 1) == 2); // As many as fit
    CHECK(camp.at(4) == "potion 3");
    CHECK(camp.at(1) == "potion 5");
    CHECK(move(4, 1) == 0); // Full
    CHECK(move(4, 2) == 3); // Something else: they change places
    CHECK(camp.at(4) == "rock 2");
    CHECK(camp.at(2) == "potion 3");
    CHECK(move(2, 4, 1) == 0); // Not with a part of a stack
    CHECK(move(2, 0, 1) == 1); // But that can go to an empty slot
    CHECK(camp.at(0) == "potion 1");
    CHECK(camp.at(2) == "potion 2");
    CHECK(move(3, 0) == 0); // Nothing there
    CHECK(move(0, 0) == 0);
    CHECK(move(0, 99) == 0);
    CHECK(move(-1, 0) == 0);
    CHECK(move(0, 3, 0) == 0);
    CHECK(camp.told().empty()); // It's still the hero's

    CHECK(camp.items.split(camp.registry, camp.hero, 1, 2) == 3);
    CHECK(camp.at(1) == "potion 3");
    CHECK(camp.at(3) == "potion 2");
    CHECK(camp.items.split(camp.registry, camp.hero, 1, 3) == -1); // That's all of it
    CHECK(camp.items.split(camp.registry, camp.hero, 1, 0) == -1);
    CHECK(camp.items.split(camp.registry, camp.hero, 1, 1) == 5);
    CHECK(camp.items.split(camp.registry, camp.hero, 1, 1) == -1); // No slot left

    // Between two
    CHECK(camp.items.move(camp.registry, camp.hero, 1, camp.chest, 3) == 2);
    CHECK(camp.told() == Told{"Removed potion 2 @1", "Added (chest) potion 2 @3"});
    CHECK(camp.items.move(camp.registry, camp.hero, 4, camp.chest, 3) == 2);
    CHECK(camp.at(4) == "potion 2");
    CHECK(camp.at(camp.chest, 3) == "rock 2");
    CHECK(camp.told() == Told{"Removed (chest) potion 2 @3", "Added potion 2 @4", "Removed rock 2 @4",
                              "Added (chest) rock 2 @3"});
    CHECK(camp.items.move(camp.registry, camp.hero, 0, kNullEntity, 0) == 0);
}

TEST_CASE("Items: equipment changes the attributes (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    for (const char* item : {"sword", "helmet", "axe", "axe", "rock"}) {
        camp.items.give(registry, camp.hero, item);
    }
    camp.told();
    CHECK(camp.items.move(registry, camp.hero, 1, 6) == 0); // A helmet isn't a weapon
    CHECK(camp.items.move(registry, camp.hero, 4, 7) == 0);
    CHECK(camp.items.equip(registry, camp.hero, 4) == -1);
    CHECK(camp.items.equip(registry, camp.hero, 5) == -1);
    CHECK(camp.told().empty());

    CHECK(camp.items.equip(registry, camp.hero, 0) == 6);
    CHECK(camp.items.equip(registry, camp.hero, 1) == 7);
    CHECK(camp.value("power") == 15.0f);
    CHECK(camp.value("speed") == 9.0f);
    CHECK(camp.value("armor") == 2.0f);
    CHECK(camp.told() == Told{"Equipped sword 1 @6", "Equipped helmet 1 @7"});
    CHECK(registry.get<Attributes>(camp.hero).modifiers()[0].source == "sword");
    CHECK(camp.bag().count("sword") == 0);
    CHECK(camp.items.take(registry, camp.hero, "sword") == 0); // It's in the hand
    CHECK(camp.items.equip(registry, camp.hero, 6) == -1);

    CHECK(camp.items.equip(registry, camp.hero, 2) == 8); // The other hand was empty
    CHECK(camp.value("power") == 22.0f);
    CHECK(camp.items.equip(registry, camp.hero, 3) == 6); // Now the first one has to do
    CHECK(camp.at(3) == "sword 1");
    CHECK(camp.value("power") == 24.0f);
    CHECK(camp.value("speed") == 10.0f);
    CHECK(camp.told() == Told{"Equipped axe 1 @8", "Unequipped sword 1 @6", "Equipped axe 1 @6"});

    CHECK(camp.items.unequip(registry, camp.hero, 8) == 0);
    CHECK(camp.value("power") == 17.0f);
    CHECK(camp.items.unequip(registry, camp.hero, 8) == -1);
    CHECK(camp.items.unequip(registry, camp.hero, 0) == -1);
    CHECK(camp.items.discard(registry, camp.hero, 6) == 1);
    CHECK(camp.value("power") == 10.0f);
    CHECK(camp.told() == Told{"Unequipped axe 1 @8", "Unequipped axe 1 @6", "Removed axe 1 @6"});
    CHECK(registry.get<Attributes>(camp.hero).modifiers().size() == 1); // The helmet

    camp.items.give(registry, camp.hero, "rock", 100);
    CHECK(camp.items.unequip(registry, camp.hero, 7) == -1); // Nowhere to put it
    CHECK(camp.value("armor") == 2.0f);
}

TEST_CASE("Items: attributes that come later, slots changed by hand, new data (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    const Entity late = registry.create();
    registry.add<Inventory>(late).addEquipment("hand");
    registry.get<Inventory>(late).slots[0].item = "axe";
    registry.get<Inventory>(late).slots[0].count = 1;
    camp.items.update(registry);
    CHECK(registry.get<Inventory>(late).changed); // Not yet
    registry.add<Attributes>(late).define({"power", 1.0f});
    camp.items.update(registry);
    CHECK(registry.get<Attributes>(late).value("power") == 8.0f);
    CHECK_FALSE(registry.get<Inventory>(late).changed);
    camp.items.update(registry);
    CHECK(registry.get<Attributes>(late).modifiers().size() == 1);

    camp.items.add(*parseItemText(R"({"format": "mge-items", "items": {
        "axe": {"equip": {"modifiers": [{"attribute": "power", "value": 20}]}}, "club": {}}})"));
    CHECK(camp.items.library().item("sword"));
    camp.items.update(registry);
    CHECK(registry.get<Attributes>(late).value("power") == 21.0f);
    camp.items.use(ItemLibrary{}); // What was added stays on top
    CHECK(camp.items.library().item("club"));
    CHECK_FALSE(camp.items.library().item("sword"));
    camp.items.update(registry);
    CHECK(registry.get<Attributes>(late).value("power") == 21.0f);

    // What the data doesn't know any more can still be moved and thrown away
    camp.bag().slots[0].item = "relic";
    camp.bag().slots[0].count = 7;
    CHECK(camp.items.move(registry, camp.hero, 0, 1) == 7);
    CHECK(camp.items.move(registry, camp.hero, 1, 6) == 0);
    camp.items.sort(registry, camp.hero);
    CHECK(camp.at(0) == "relic 7");
    CHECK(camp.items.discard(registry, camp.hero, 0, 3) == 3);
    CHECK(camp.at(0) == "relic 4");
}

TEST_CASE("Items: slots for something, and a full stack that got too large (#515)") {
    Camp camp;
    const int quiver = camp.bag().addSlots(1, "ammo");
    camp.items.give(camp.registry, camp.hero, "sword", 6);
    CHECK(camp.items.give(camp.registry, camp.hero, "potion") == 0);
    CHECK(camp.items.give(camp.registry, camp.hero, "arrow", 50) == 20);
    CHECK(camp.at(quiver) == "arrow 20");
    CHECK(camp.items.move(camp.registry, camp.hero, quiver, 0) == 0); // The sword can't go there
    CHECK(camp.items.split(camp.registry, camp.hero, quiver, 5) == -1);

    camp.items.add(*parseItemText(R"({"format": "mge-items", "items": {"arrow": {"maxStack": 10}}})"));
    CHECK(camp.items.give(camp.registry, camp.hero, "arrow", 5) == 0);
    CHECK(camp.at(quiver) == "arrow 20");
    CHECK(camp.items.move(camp.registry, camp.hero, quiver, camp.chest, 0) == 20);
}

TEST_CASE("Items: one that isn't like the others (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    const Entity excalibur = registry.create();
    CHECK(camp.items.give(registry, camp.hero, "rock", 1) == 1);
    CHECK(camp.items.give(registry, camp.hero, "rock", 1, excalibur) == 1);
    CHECK(camp.items.give(registry, camp.hero, "rock", 3) == 3); // Two onto the first one, not onto that
    CHECK(camp.at(0) == "rock 3");
    CHECK(camp.at(1) == "rock 1");
    CHECK(camp.at(2) == "rock 1");
    CHECK(camp.items.move(registry, camp.hero, 2, 1) == 1); // They change places
    CHECK(camp.bag().slots[2].instance == excalibur);
    CHECK(camp.bag().slots[1].instance.isNull());
    camp.items.sort(registry, camp.hero);
    CHECK(camp.bag().count("rock") == 5);
    camp.told();

    camp.registry.get<Inventory>(camp.chest).slots.resize(1);
    CHECK(camp.items.give(registry, camp.chest, "sword", 1, excalibur) == 1);
    CHECK(camp.items.give(registry, camp.chest, "sword", 1, excalibur) == 0);
    CHECK(camp.items.move(registry, camp.chest, 0, camp.hero, 6) == 1);
    camp.events.dispatch();
    for (const ItemEvent& event : camp.seen) {
        CHECK(event.instance == excalibur);
    }
    CHECK(camp.told() == Told{"Added (chest) sword 1 @0", "Equipped sword 1 @6", "Removed (chest) sword 1 @0",
                              "Added sword 1 @6"});
    // The same item but another one: its enchantments may be others
    const Entity other = registry.create();
    CHECK(camp.items.give(registry, camp.hero, "sword", 1, other) == 1);
    camp.told();
    CHECK(camp.items.move(registry, camp.hero, camp.bag().addSlots(1), 6) == 0);
    int slot = 0;
    while (camp.bag().slots[static_cast<std::size_t>(slot)].instance != other) {
        ++slot;
    }
    CHECK(camp.items.move(registry, camp.hero, slot, 6) == 1);
    CHECK(camp.told() == Told{"Unequipped sword 1 @6", "Equipped sword 1 @6"});
    CHECK(camp.value("power") == 15.0f);
}

TEST_CASE("Items: using them (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    camp.items.give(registry, camp.hero, "potion", 2);
    camp.items.give(registry, camp.hero, "salve");
    camp.items.give(registry, camp.hero, "rock");
    camp.told();
    const auto use = [&](int slot, Entity target = kNullEntity) {
        return camp.items.useItem(registry, camp.magic, camp.hero, slot, target);
    };
    CHECK(use(0));
    CHECK(camp.value("health") == 60.0f);
    CHECK(registry.get<Abilities>(camp.hero).findEffect("warm")->source == camp.hero);
    CHECK(camp.at(0) == "potion 1");
    CHECK(camp.told() == Told{"Used potion 1 @0", "Removed potion 1 @0"});
    CHECK(use(1));
    CHECK(camp.at(1) == "salve 1"); // It's never used up
    CHECK_FALSE(use(2));            // It has no use
    CHECK_FALSE(use(3));
    CHECK_FALSE(use(77));
    registry.get<Abilities>(camp.hero).addTag("cursed");
    CHECK_FALSE(use(0)); // It would do nothing, so it's still there
    CHECK(camp.at(0) == "potion 1");
    CHECK(use(0, camp.chest)); // On somebody else
    CHECK(camp.at(0).empty());
    CHECK(registry.get<Abilities>(camp.chest).findEffect("warm")->source == camp.hero);
}

TEST_CASE("Items: order and weight (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    std::vector<InventorySlot>& slots = camp.bag().slots;
    const auto set = [&](std::size_t slot, const char* item, int count) {
        slots[slot].item = item;
        slots[slot].count = count;
    };
    set(0, "sword", 1);
    set(1, "potion", 2);
    set(2, "axe", 1);
    set(4, "potion", 4);
    set(5, "arrow", 3);
    camp.items.equip(registry, camp.hero, 2);
    CHECK(camp.items.weight(registry, camp.hero) == doctest::Approx(3.0f + 6 * 0.5f + 4.0f + 3 * 0.1f));
    camp.told();
    camp.items.sort(registry, camp.hero);
    CHECK(camp.at(0) == "arrow 3"); // "ammo.arrow", "potion", "weapon.sword"
    CHECK(camp.at(1) == "potion 5");
    CHECK(camp.at(2) == "potion 1");
    CHECK(camp.at(3) == "sword 1");
    CHECK(camp.at(4).empty());
    CHECK(camp.at(6) == "axe 1");
    CHECK(camp.told().empty());
    CHECK(camp.items.weight(registry, kNullEntity) == 0.0f);
}

TEST_CASE("Items: nothing is lost or made, whatever happens (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    Pcg32 random(515);
    const char* const names[] = {"potion", "arrow", "sword", "axe", "helmet", "rock"};
    std::map<std::string, int> all;
    const auto count = [&] {
        std::map<std::string, int> found;
        for (const Entity entity : {camp.hero, camp.chest}) {
            for (const InventorySlot& slot : registry.get<Inventory>(entity).slots) {
                CHECK(slot.count >= 0);
                CHECK(slot.item.empty() == slot.empty());
                if (!slot.empty()) {
                    CHECK(slot.count <= camp.items.library().item(slot.item)->maxStack);
                    CHECK(camp.items.accepts(slot, slot.item));
                    found[slot.item] += slot.count;
                }
            }
        }
        return found;
    };
    const auto slotOf = [&](Entity entity) { return random.range(-1, entity == camp.hero ? 10 : 5); };
    for (int i = 0; i < 5000; ++i) {
        const Entity from = random.range(0, 2) ? camp.hero : camp.chest;
        const Entity to = random.range(0, 2) ? camp.hero : camp.chest;
        const std::string item = names[random.range(0, 6)];
        switch (random.range(0, 8)) {
        case 0: all[item] += camp.items.give(registry, to, item, random.range(0, 8)); break;
        case 1: all[item] -= camp.items.take(registry, from, item, random.range(0, 8)); break;
        case 2: camp.items.sort(registry, from); break;
        case 3: camp.items.split(registry, from, slotOf(from), random.range(0, 5)); break;
        case 4: camp.items.equip(registry, from, slotOf(from)); break;
        case 5: camp.items.unequip(registry, from, slotOf(from)); break;
        default: camp.items.move(registry, from, slotOf(from), to, slotOf(to), random.range(0, 9) + 1); break;
        }
        for (auto entry = all.begin(); entry != all.end();) {
            entry = entry->second == 0 ? all.erase(entry) : std::next(entry);
        }
        REQUIRE(count() == all);
        float power = 10.0f;
        for (const std::size_t hand : {6u, 8u}) {
            const std::string& held = camp.bag().slots[hand].item;
            power += held == "sword" ? 5.0f : held == "axe" ? 7.0f : 0.0f;
        }
        REQUIRE(camp.value("power") == power);
    }
}

TEST_CASE("Items: saves (#515)") {
    Reflection reflection;
    registerCoreComponents(reflection);
    registerGameplayComponents(reflection);
    Camp camp;
    camp.items.give(camp.registry, camp.hero, "potion", 7);
    camp.items.give(camp.registry, camp.hero, "sword");
    camp.items.give(camp.registry, camp.hero, "axe", 1, camp.chest); // Any entity will do
    camp.items.equip(camp.registry, camp.hero, 2);
    camp.bag().addSlots(1, "ammo");
    camp.items.update(camp.registry);

    const json::Value scene = saveScene(camp.registry, reflection);
    const json::ParseResult text = json::parse(json::write(scene));
    REQUIRE(text);
    Camp loaded;
    loaded.registry.destroy(loaded.hero);
    loaded.registry.destroy(loaded.chest);
    CHECK(loadScene(loaded.registry, reflection, *text.value).warnings.empty());
    loaded.registry.each<Inventory>([&](Entity entity, Inventory& inventory) {
        (inventory.slots.size() > 4 ? loaded.hero : loaded.chest) = entity;
    });
    for (int step = 0; step < 2; ++step) { // Before the first update, and after it
        CHECK(loaded.bag().slots.size() == 10);
        CHECK(loaded.at(0) == "potion 5");
        CHECK(loaded.at(1) == "potion 2");
        CHECK(loaded.at(6) == "sword 1");
        CHECK(loaded.bag().slots[3].instance == loaded.chest);
        CHECK(loaded.bag().find("head") == 7);
        CHECK(loaded.bag().slots[9].accepts == "ammo");
        CHECK(loaded.value("power") == 15.0f);
        CHECK(loaded.registry.get<Attributes>(loaded.hero).modifiers().size() == 2);
        loaded.items.update(loaded.registry);
    }
    CHECK(loaded.items.unequip(loaded.registry, loaded.hero, 6) >= 0);
    CHECK(loaded.value("power") == 10.0f);

    // By hand, with something in its hand
    const json::ParseResult prefab = json::parse(R"({"Attributes": {"attributes": [{"name": "power"}]},
        "Inventory": {"slots": [{}, {"name": "hand", "equips": true, "item": "axe", "count": 1}]}})");
    REQUIRE(prefab);
    const Entity orc = loaded.registry.create();
    CHECK(loadComponents(loaded.registry, reflection, orc, *prefab.value).empty());
    loaded.items.update(loaded.registry);
    CHECK(loaded.registry.get<Attributes>(orc).value("power") == 7.0f);
    // Into the one that there is
    loaded.registry.get<Inventory>(orc).changed = false;
    CHECK(loadComponents(loaded.registry, reflection, orc, *prefab.value).empty());
    CHECK(loaded.registry.get<Inventory>(orc).changed);
}

TEST_CASE("Items: mistakes in the data say where they are (#515)") {
    using Errors = std::vector<std::string>;
    CHECK(errorsOf("{}").empty());
    CHECK(errorsOf("3") == Errors{"/items/x: expected an object"});
    CHECK(errorsOf(R"({"stack": 3})") == Errors{"/items/x/stack: unknown member"});
    CHECK(errorsOf(R"({"maxStack": 0})") == Errors{"/items/x/maxStack: expected a whole number, 1 or more"});
    CHECK(errorsOf(R"({"weight": -1})") == Errors{"/items/x/weight: it can't be negative"});
    CHECK(errorsOf(R"({"use": {}})") == Errors{"/items/x/use: it needs \"effects\""});
    CHECK(errorsOf(R"({"use": 3})") == Errors{"/items/x/use: expected an object"});
    CHECK(errorsOf(R"({"maxStack": 2, "equip": {"modifiers": []}})") ==
          Errors{"/items/x/equip: only for items with a \"maxStack\" of 1"});
    CHECK(errorsOf(R"({"equip": {"modifiers": [{"attribute": "a", "op": "plus"}]}})").size() == 1);
    std::vector<std::string> errors;
    CHECK_FALSE(parseItemText(R"({"format": "mge-abilities"})", &errors));
    CHECK_FALSE(parseItemText(R"({"format": "mge-items", "items": [], "version": 2})", &errors));
    CHECK_FALSE(parseItemText("{", &errors));
    CHECK_FALSE(parseItemText(R"({"format": "mge-items", "items": {"": {}}})", nullptr));
    REQUIRE(errors.size() == 4);
    CHECK(errors[0] == "/format: expected \"mge-items\"");
    CHECK(errors[1] == "/version: this engine reads version 1");
    CHECK(errors[2] == "/items: expected an object");

    const ItemLibrary library = *parseItemText(kItems);
    CHECK(library.item("sword")->title == "Iron sword");
    CHECK(library.item("arrow")->title == "arrow");
    CHECK(library.item("sword")->data["price"].asNumber() == 120.0);
    CHECK(library.item("sword")->hasTag("weapon"));
    CHECK_FALSE(library.item("sword")->hasTag("weap"));
}

TEST_CASE("Items: files load and reload (#515)") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path();
    const auto write = [&](const char* name, const std::string& text) {
        std::ofstream(folder / name) << text;
        return folder / name;
    };
    const auto file =
        write("mge_test_515_a.items.json", R"({"format": "mge-items", "items": {"a": {"weight": 1}}})");
    const auto other =
        write("mge_test_515_b.items.json", R"({"format": "mge-items", "items": {"b": {"weight": 2}}})");
    AssetManager assets;
    registerItemLoader(assets);
    const Handle<ItemLibrary> handle = assets.load<ItemLibrary>(file);
    const Handle<ItemLibrary> second = assets.load<ItemLibrary>(other);
    assets.finishAll();
    Registry registry;
    ItemSystem items;
    items.add(*parseItemText(R"({"format": "mge-items", "items": {"mine": {}}})"));
    items.use(handle);
    CHECK_FALSE(items.library().item("a"));
    items.update(registry);
    REQUIRE(items.library().item("a"));
    CHECK(items.library().item("mine")); // It stays on top
    items.use(second);                   // Another file, of the same version as this one
    items.update(registry);
    CHECK(items.library().item("b"));
    CHECK_FALSE(items.library().item("a"));
    items.use(handle);
    items.update(registry);
    CHECK(items.library().item("a")->weight == 1.0f);

    write("mge_test_515_a.items.json", R"({"format": "mge-items", "items": {"a": {"weight": 5}}})");
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::seconds(5));
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    items.update(registry);
    CHECK(items.library().item("a")->weight == 5.0f);
    std::filesystem::remove(file);
    std::filesystem::remove(other);
}

TEST_CASE("Items: what must not happen (#515)") {
    Camp camp;
    Registry& registry = camp.registry;
    CHECK(camp.bag().find("") == -1); // Plain slots have no name
    const Entity marked = registry.create();

    // A plain one doesn't join one that isn't
    camp.items.give(registry, camp.hero, "rock", 1);
    camp.items.give(registry, camp.hero, "rock", 1, marked);
    CHECK(camp.items.move(registry, camp.hero, 0, 1) == 1);
    CHECK(camp.bag().slots[0].instance == marked);
    CHECK(camp.bag().slots[1].count == 1);
    CHECK(camp.items.move(registry, camp.hero, 0, 1) == 1); // Nor the other way round
    CHECK(camp.bag().slots[1].instance == marked);
    // Sorting doesn't join them either, nor lose which is which
    camp.items.give(registry, camp.hero, "rock", 1);
    camp.items.sort(registry, camp.hero);
    int plain = 0;
    int others = 0;
    for (const InventorySlot& slot : camp.bag().slots) {
        plain += slot.instance.isNull() ? slot.count : 0;
        others += slot.instance == marked ? slot.count : 0;
    }
    CHECK(plain == 2);
    CHECK(others == 1);

    // A count that makes no sense
    camp.items.take(registry, camp.hero, "rock", 100);
    camp.items.give(registry, camp.hero, "potion", 5);
    camp.told();
    CHECK(camp.items.discard(registry, camp.hero, 0, -2) == 0);
    CHECK(camp.items.discard(registry, camp.hero, 0, 0) == 0);
    CHECK(camp.items.take(registry, camp.hero, "potion", -2) == 0);
    CHECK(camp.at(0) == "potion 5");
    // Onto a full stack: nobody hears of nothing
    camp.registry.get<Inventory>(camp.chest).slots[0].item = "potion";
    camp.registry.get<Inventory>(camp.chest).slots[0].count = 5;
    CHECK(camp.items.move(registry, camp.hero, 0, camp.chest, 0) == 0);
    CHECK(camp.told().empty());

    // One of its own kind doesn't go where it's not accepted, or into the hand by itself
    const Entity bearer = registry.create();
    registry.add<Inventory>(bearer).addSlots(1, "ammo");
    registry.get<Inventory>(bearer).addEquipment("hand", "weapon");
    CHECK(camp.items.give(registry, bearer, "sword", 1, marked) == 0);

    // What is worn, and what has a slot of its own, stays there when the rest is put in order
    camp.bag().addSlots(1, "ammo");
    CHECK(camp.items.give(registry, camp.hero, "arrow", 200) > 0);
    const std::string quiver = camp.at(9);
    camp.items.take(registry, camp.hero, "potion", 5);
    camp.items.give(registry, camp.hero, "sword");
    CHECK(camp.items.equip(registry, camp.hero, 0) == 6);
    camp.items.sort(registry, camp.hero);
    CHECK(camp.at(6) == "sword 1");
    CHECK(camp.at(9) == quiver);
}

TEST_CASE("Items: modifiers stay in step with what is worn (#515)") {
    Registry registry;
    ItemLibrary library = *parseItemText(kItems);
    library.items["sword"].modifiers[0].duration = 0.5f; // By hand: files can't say it
    ItemSystem items;
    items.use(std::move(library));
    items.update(registry);
    const Entity hero = registry.create();
    Inventory& bag = registry.add<Inventory>(hero);
    bag.addSlots(1);
    bag.addEquipment("hand");
    items.update(registry);
    items.give(registry, hero, "sword");
    items.equip(registry, hero, 0);
    items.update(registry); // No Attributes yet: it goes on trying
    Attributes& stats = registry.add<Attributes>(hero);
    stats.define({"power", 1.0f});
    items.update(registry);
    CHECK(stats.value("power") == 6.0f);
    stats.update(1.0f);
    CHECK(stats.value("power") == 6.0f); // As long as it's worn
    CHECK(bag.slots[1].modifiers.size() == 2);
    items.sort(registry, hero);
    CHECK(bag.slots[1].item == "sword");
    items.unequip(registry, hero, 1);
    CHECK(bag.slots[1].modifiers.empty());
    CHECK(stats.modifiers().empty());
}

TEST_CASE("Items: the system in the fixed step (#515)") {
    World world;
    ItemSystem items;
    items.use(*parseItemText(kItems));
    addItemSystem(world, items);
    addAttributeSystem(world, nullptr);
    const Entity hero = world.registry().create();
    world.registry().add<Attributes>(hero).define({"power", 1.0f});
    Inventory& bag = world.registry().add<Inventory>(hero);
    bag.addEquipment("hand");
    bag.slots[0].item = "sword";
    bag.slots[0].count = 1;
    world.run(SystemPhase::Fixed, 1.0f / 60.0f);
    CHECK(world.registry().get<Attributes>(hero).value("power") == 6.0f);
}

namespace {
    ui::UiInput mouseAt(glm::vec2 position, bool down = false, bool pressed = false, bool released = false) {
        ui::UiInput input;
        input.mouse = position;
        input.mouseDown = down;
        input.mousePressed = pressed;
        input.mouseReleased = released;
        return input;
    }
} // namespace

TEST_CASE("Items: dragging them on screen (#515)") {
    Camp camp;
    camp.items.give(camp.registry, camp.hero, "potion", 5);
    camp.items.give(camp.registry, camp.hero, "sword");
    ui::Context context;
    ui::InventoryUi bags;
    ui::InventoryUi::Options options;
    options.columns = 3;
    options.cell = 40.0f;
    std::vector<ui::Rect> cells;
    bags.drawItem = [&](ui::Context& ui, const ui::Rect& rect, const InventorySlot& slot,
                        const ItemDef* def) { ui::InventoryUi::drawLetters(ui, rect, slot, def); };
    ui::InventoryUi::Result hero, chest;
    // The hero at the left, 3 by 3; the chest at x = 200, 3 + 1
    const auto frame = [&](const ui::UiInput& input) {
        context.begin({400, 200}, input);
        context.beginPanel("left", ui::Rect{{0, 0}, {180, 200}});
        hero = bags.slots(context, camp.items, camp.registry, camp.hero, 0, 9, options);
        context.endPanel();
        context.beginPanel("right", ui::Rect{{200, 0}, {180, 200}});
        chest = bags.slots(context, camp.items, camp.registry, camp.chest, 0, 99, options);
        context.endPanel();
        bags.drawDragged(context, camp.items, camp.registry);
        context.end();
    };
    const auto cell = [&](float x, int slot) {
        const float step = 40.0f + context.style().spacing;
        return glm::vec2(x + context.style().padding + 20.0f + step * static_cast<float>(slot % 3),
                         context.style().padding + 20.0f + step * static_cast<float>(slot / 3));
    };
    const auto drag = [&](glm::vec2 from, glm::vec2 to) {
        frame(mouseAt(from));
        frame(mouseAt(from, true, true));
        frame(mouseAt(to, true));
        frame(mouseAt(to, false, false, true));
    };
    frame(mouseAt(cell(0, 1)));
    CHECK(hero.pointed == 1);
    CHECK(chest.pointed == -1);

    drag(cell(0, 0), cell(200, 3));
    CHECK(chest.moved == 5);
    CHECK(camp.at(camp.chest, 3) == "potion 5");
    CHECK(camp.at(0).empty());
    drag(cell(0, 1), cell(0, 6)); // Into the hand
    CHECK(hero.moved == 1);
    CHECK(camp.value("power") == 15.0f);
    drag(cell(200, 3), cell(0, 7)); // Potions don't go on the head
    CHECK(hero.moved == 0);
    CHECK(camp.at(camp.chest, 3) == "potion 5");
    options.half = true;
    drag(cell(200, 3), cell(0, 4));
    CHECK(camp.at(4) == "potion 3");
    CHECK(camp.at(camp.chest, 3) == "potion 2");
    drag(cell(0, 4), {390, 190}); // Nowhere
    CHECK(camp.at(4) == "potion 3");

    // Whoever is shown may be gone, also while something of theirs is carried
    frame(mouseAt(cell(200, 3)));
    frame(mouseAt(cell(200, 3), true, true));
    frame(mouseAt(cell(0, 0), true));
    camp.registry.destroy(camp.chest);
    frame(mouseAt(cell(0, 0), false, false, true));
    CHECK(camp.at(0).empty());
    camp.chest = camp.registry.create();
    camp.registry.add<Inventory>(camp.chest).addSlots(4);
    drag(cell(0, 4), cell(200, 0));
    CHECK(camp.at(camp.chest, 0) == "potion 2");
}
