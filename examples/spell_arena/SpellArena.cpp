#include "SpellArena.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace spell_arena {

    using mge::Abilities;
    using mge::AbilityCheck;
    using mge::AbilityEvent;
    using mge::Attributes;
    using mge::Entity;

    namespace {
        constexpr float kBoltSpeed = 16.0f;
        constexpr float kReach = 1.1f; // Of the mage, for what is on the floor

        glm::vec2 towards(glm::vec2 from, glm::vec2 to) {
            const float distance = glm::length(to - from);
            return distance > 1e-4f ? (to - from) / distance : glm::vec2(0.0f);
        }
    } // namespace

    Game::Game(std::uint64_t seed) : m_random(seed, 1), m_luck(seed, 2) {
        mge::addItemSystem(m_world, m_items);
        mge::addAbilitySystem(m_world, m_magic);
        mge::addAttributeSystem(m_world, &m_bus);
        m_mage = spawn(Kind::Mage, kField * 0.5f);
        mge::Inventory& bag = registry().add<mge::Inventory>(m_mage);
        bag.addSlots(kBagSlots);
        bag.addEquipment("staff", "weapon.staff");
        bag.addEquipment("body", "armor.body");
        bag.addEquipment("feet", "armor.feet");
        m_bus.subscribe<AbilityEvent>([this](const AbilityEvent& event) { used(event); });
        m_bus.subscribe<mge::AttributeChanged>([this](const mge::AttributeChanged& change) {
            const Body* body =
                registry().valid(change.entity) ? registry().tryGet<Body>(change.entity) : nullptr;
            if (!body || change.attribute != "health") {
                return;
            }
            const float by = change.after - change.before;
            m_events.push_back({by < 0.0f ? Event::Kind::Hurt : Event::Kind::Healed, body->position,
                                std::abs(by), change.entity == m_mage});
        });
    }

    float Game::value(Entity entity, const char* attribute) {
        const Attributes* stats = registry().tryGet<Attributes>(entity);
        return stats ? stats->value(attribute) : 0.0f;
    }

    Entity Game::spawn(Kind kind, glm::vec2 position) {
        const Entity entity = registry().create();
        const bool ogre = kind == Kind::Ogre;
        registry().add<Body>(entity, Body{kind, position, {1.0f, 0.0f}, ogre ? 0.9f : 0.5f});
        Attributes stats;
        const float health = kind == Kind::Mage ? 100.0f : ogre ? 60.0f : 18.0f;
        stats.define({"maxHealth", health});
        stats.define({"health", health, 0.0f, mge::Attribute::kNoLimit, "maxHealth"});
        stats.define({"speed", kind == Kind::Mage ? 5.5f : ogre ? 2.2f : 3.4f});
        stats.define({"power", kind == Kind::Mage ? 6.0f : ogre ? 14.0f : 5.0f});
        Abilities abilities;
        if (kind == Kind::Mage) {
            stats.define({"mana", 100.0f, 0.0f, 100.0f});
            for (const char* spell : kSpells) {
                abilities.grant(spell);
            }
        } else {
            abilities.grant(ogre ? "slam" : "claw");
        }
        registry().add<Attributes>(entity, std::move(stats));
        registry().add<Abilities>(entity, std::move(abilities));
        return entity;
    }

    void Game::pack() {
        m_items.give(registry(), m_mage, "red_potion", 2);
        m_items.give(registry(), m_mage, "blue_potion", 1);
        m_items.give(registry(), m_mage, "oak_staff");
    }

    bool Game::use(int slot) {
        const mge::Inventory& bag = registry().get<mge::Inventory>(m_mage);
        if (slot < 0 || slot >= static_cast<int>(bag.slots.size())) {
            return false;
        }
        if (bag.slots[static_cast<std::size_t>(slot)].equips) {
            return m_items.unequip(registry(), m_mage, slot) >= 0;
        }
        return m_items.useItem(registry(), m_magic, m_mage, slot) ||
               m_items.equip(registry(), m_mage, slot) >= 0;
    }

    void Game::drop(int slot) {
        const mge::Inventory& bag = registry().get<mge::Inventory>(m_mage);
        if (slot < 0 || slot >= static_cast<int>(bag.slots.size())) {
            return;
        }
        const std::string item = bag.slots[static_cast<std::size_t>(slot)].item;
        const int count = m_items.discard(registry(), m_mage, slot);
        if (count > 0) {
            const Body& body = registry().get<Body>(m_mage);
            // Towards the middle at the walls: further than the mage reaches
            glm::vec2 way = body.facing * (kReach + 0.6f);
            const glm::vec2 there = body.position + way;
            if (glm::clamp(there, glm::vec2(0.5f), kField - 0.5f) != there) {
                way = towards(body.position, kField * 0.5f) * (kReach + 0.6f);
            }
            m_loot.push_back({body.position + way, item, count});
        }
    }

    // Imps carry potions sometimes, ogres always something to wear
    void Game::leave(const Body& body) {
        const float luck = m_luck.nextFloat01();
        const char* item = nullptr;
        if (body.kind == Kind::Ogre) {
            item = luck < 0.34f ? "ember_staff" : luck < 0.67f ? "wool_robe" : "quick_boots";
        } else if (luck < 0.45f) {
            item = luck < 0.25f ? "red_potion" : luck < 0.4f ? "blue_potion" : "wool_robe";
        }
        if (item) {
            m_loot.push_back({body.position, item, 1});
        }
    }

    void Game::pickUp() {
        const glm::vec2 from = registry().get<Body>(m_mage).position;
        for (Loot& loot : m_loot) {
            if (glm::length(loot.position - from) > kReach) {
                continue;
            }
            const int taken = m_items.give(registry(), m_mage, loot.item, loot.count);
            loot.count -= taken; // The rest stays: the bag is full
            if (taken > 0) {
                Event event{Event::Kind::Found, loot.position, static_cast<float>(taken), true};
                event.item = loot.item;
                m_events.push_back(std::move(event));
            }
        }
        m_loot.erase(
            std::remove_if(m_loot.begin(), m_loot.end(), [](const Loot& loot) { return loot.count <= 0; }),
            m_loot.end());
    }

    std::vector<Entity> Game::monsters() {
        std::vector<Entity> all;
        registry().each<Body>([&](Entity entity, const Body& body) {
            if (body.kind != Kind::Mage) {
                all.push_back(entity);
            }
        });
        return all;
    }

    void Game::startWave() {
        ++m_wave;
        for (int i = 0; i < 2 + 2 * m_wave; ++i) {
            const float angle = m_random.nextFloat01() * 6.2831853f;
            const glm::vec2 edge =
                kField * 0.5f + glm::vec2(std::cos(angle), std::sin(angle)) * kField.x * 0.6f;
            spawn(i % 5 == 4 ? Kind::Ogre : Kind::Imp, glm::clamp(edge, glm::vec2(1.0f), kField - 1.0f));
        }
    }

    // An ability was used: here is what the data can't know
    void Game::used(const AbilityEvent& event) {
        if (event.kind != AbilityEvent::Kind::Used || event.entity != m_mage) {
            return;
        }
        const glm::vec2 from = registry().get<Body>(m_mage).position;
        if (event.name == "bolt") {
            m_bolts.push_back({from + m_aim * 0.7f, m_aim * kBoltSpeed, 1.5f});
            m_events.push_back({Event::Kind::Bolt, from});
        } else if (event.name == "nova") {
            for (const Entity monster : monsters()) {
                if (glm::length(registry().get<Body>(monster).position - from) < kNovaRadius) {
                    m_magic.apply(registry(), monster, "frozen", m_mage);
                }
            }
            m_events.push_back({Event::Kind::Nova, from});
        }
    }

    void Game::moveMage(const Input& input, float dt) {
        Body& body = registry().get<Body>(m_mage);
        const float length = glm::length(input.move);
        if (length > 0.1f) {
            const glm::vec2 way = input.move / std::max(length, 1.0f);
            body.position += way * value(m_mage, "speed") * dt;
            body.position = glm::clamp(body.position, glm::vec2(body.radius), kField - body.radius);
            // Healing takes standing still
            if (registry().get<Abilities>(m_mage).casting == "mend") {
                m_magic.cancel(registry(), m_mage);
            }
        }
        if (glm::length(input.aim) > 0.1f) {
            m_aim = body.facing = glm::normalize(input.aim);
        }
        if (input.drink) {
            drinkPotion(input.drink);
        }
        if (input.spell) {
            const AbilityCheck check =
                m_magic.cast(registry(), m_mage, kSpells[static_cast<std::size_t>(*input.spell)]);
            if (check != AbilityCheck::Ok) {
                m_events.push_back({Event::Kind::Refused, body.position, 0.0f, true, check});
            }
        }
    }

    void Game::drinkPotion(const char* item) {
        const std::vector<mge::InventorySlot>& slots = registry().get<mge::Inventory>(m_mage).slots;
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].item == item) {
                m_items.useItem(registry(), m_magic, m_mage, static_cast<int>(i));
                return;
            }
        }
    }

    void Game::moveMonsters(float dt) {
        const glm::vec2 target = registry().get<Body>(m_mage).position;
        const std::vector<Entity> all = monsters();
        for (const Entity monster : all) {
            Body& body = registry().get<Body>(monster);
            glm::vec2 way = towards(body.position, target);
            body.facing = way;
            const float reach = body.radius + 0.5f + 0.4f;
            if (glm::length(target - body.position) < reach) {
                m_magic.cast(registry(), monster, body.kind == Kind::Ogre ? "slam" : "claw", m_mage);
                way = glm::vec2(0.0f);
            }
            for (const Entity other : all) { // They keep apart
                const Body& neighbour = registry().get<Body>(other);
                const float gap =
                    glm::length(body.position - neighbour.position) - body.radius - neighbour.radius;
                if (other != monster && gap < 0.2f) {
                    way += towards(neighbour.position, body.position) * 0.8f;
                }
            }
            if (registry().get<Abilities>(monster).casting.empty()) {
                body.position += way * value(monster, "speed") * dt;
            }
        }
    }

    void Game::moveBolts(float dt) {
        const std::vector<Entity> all = monsters();
        for (Bolt& bolt : m_bolts) {
            bolt.position += bolt.velocity * dt;
            bolt.left -= dt;
            for (const Entity monster : all) {
                const Body& body = registry().get<Body>(monster);
                if (glm::length(body.position - bolt.position) < body.radius + 0.25f) {
                    m_magic.apply(registry(), monster, "bolt_hit", m_mage);
                    m_magic.apply(registry(), monster, "burning", m_mage);
                    bolt.left = 0.0f;
                    break;
                }
            }
        }
        m_bolts.erase(std::remove_if(m_bolts.begin(), m_bolts.end(),
                                     [](const Bolt& bolt) { return bolt.left <= 0.0f; }),
                      m_bolts.end());
    }

    void Game::bury() {
        for (const Entity monster : monsters()) {
            if (value(monster, "health") <= 0.0f) {
                const Body body = registry().get<Body>(monster);
                m_events.push_back({Event::Kind::Died, body.position});
                leave(body);
                registry().destroy(monster);
                ++m_kills;
            }
        }
    }

    void Game::step(const Input& input, float dt) {
        if (over()) {
            return;
        }
        if (!registry().get<Abilities>(m_mage).findEffect("spirit") && m_magic.library().effect("spirit")) {
            m_magic.apply(registry(), m_mage, "spirit", m_mage); // Mana comes back all the time
        }
        if (monsters().empty()) {
            startWave();
        }
        moveMage(input, dt);
        moveMonsters(dt);
        moveBolts(dt);
        m_world.run(mge::SystemPhase::Fixed, dt);
        m_bus.dispatch();
        bury();
        pickUp();
    }

    Input Game::autopilot() {
        Input input;
        const Body& body = registry().get<Body>(m_mage);
        float closest = std::numeric_limits<float>::max();
        int close = 0;
        glm::vec2 away{0.0f};
        for (const Entity monster : monsters()) {
            const glm::vec2 position = registry().get<Body>(monster).position;
            const float distance = glm::length(position - body.position);
            if (distance < closest) {
                closest = distance;
                input.aim = towards(body.position, position);
            }
            close += distance < kNovaRadius * 0.8f ? 1 : 0;
            away -= towards(body.position, position) / std::max(distance, 0.5f);
        }
        const auto ready = [&](const char* spell) {
            return m_magic.check(registry(), m_mage, spell) == AbilityCheck::Ok;
        };
        const Abilities& abilities = registry().get<Abilities>(m_mage);
        const float health = value(m_mage, "health");
        const bool mending = abilities.casting == "mend";
        const mge::Inventory& bag = registry().get<mge::Inventory>(m_mage);
        for (int i = 0; i < kBagSlots; ++i) { // Wears what it finds
            const mge::InventorySlot& slot = bag.slots[static_cast<std::size_t>(i)];
            for (int worn = kBagSlots; worn < static_cast<int>(bag.slots.size()); ++worn) {
                const mge::InventorySlot& place = bag.slots[static_cast<std::size_t>(worn)];
                const bool better =
                    place.empty() || (place.item == "oak_staff" && slot.item == "ember_staff");
                if (!slot.empty() && better && m_items.accepts(place, slot.item)) {
                    m_items.equip(registry(), m_mage, i);
                    break;
                }
            }
        }
        if (closest < 2.2f && !mending) {
            input.move = away * 3.0f + towards(body.position, kField * 0.5f) * 0.8f;
        }
        if (closest > 4.0f && !mending && !m_loot.empty()) {
            const auto nearest =
                std::min_element(m_loot.begin(), m_loot.end(), [&](const Loot& a, const Loot& b) {
                    return glm::length(a.position - body.position) < glm::length(b.position - body.position);
                });
            input.move = towards(body.position, nearest->position);
        }
        if (health < 40.0f && bag.count("red_potion") > 0) {
            input.drink = "red_potion";
        } else if (value(m_mage, "mana") < 25.0f && bag.count("blue_potion") > 0) {
            input.drink = "blue_potion";
        }
        if (close >= 3 && ready("nova")) {
            input.spell = 1;
        } else if (closest < 1.8f && health < 70.0f && ready("ward")) {
            input.spell = 2;
        } else if (health < 60.0f && closest > 3.0f && !abilities.hasTag("status.mending") && ready("mend")) {
            input.spell = 3;
            input.move = glm::vec2(0.0f);
        } else if (ready("bolt") && value(m_mage, "mana") > 40.0f) { // The rest is for the others
            input.spell = 0;
        }
        return input;
    }

} // namespace spell_arena
