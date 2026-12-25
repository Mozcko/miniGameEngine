#pragma once

#include <mge/core/EventBus.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>
#include <mge/gameplay/Abilities.h>
#include <mge/gameplay/Attributes.h>
#include <mge/gameplay/Inventory.h>

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

// The rules of the spell arena (#514): a mage and waves of imps and ogres. What each spell costs and does is
// in spells.abilities.json, and what they leave behind (#515) in arena.items.json; here is only what needs
// positions: walking, flying bolts, who is close enough.
// Headless and deterministic.
namespace spell_arena {

    constexpr glm::vec2 kField{32.0f, 18.0f}; // Metres, y down
    constexpr float kNovaRadius = 5.0f;
    constexpr std::array<const char*, 4> kSpells{"bolt", "nova", "ward", "mend"};
    constexpr int kBagSlots = 12; // Then come the equipment slots: staff, body, feet

    enum class Kind {
        Mage,
        Imp,
        Ogre
    };

    // Component
    struct Body {
        Kind kind = Kind::Mage;
        glm::vec2 position{0.0f};
        glm::vec2 facing{1.0f, 0.0f};
        float radius = 0.5f;
    };

    struct Bolt {
        glm::vec2 position{0.0f};
        glm::vec2 velocity{0.0f};
        float left = 0.0f; // Seconds
    };

    // On the floor
    struct Loot {
        glm::vec2 position{0.0f};
        std::string item;
        int count = 1;
    };

    struct Input {
        glm::vec2 move{0.0f};
        glm::vec2 aim{1.0f, 0.0f};   // Direction
        std::optional<int> spell{};  // Place in kSpells
        const char* drink = nullptr; // "red_potion", "blue_potion"
    };

    // What there is to show or to hear
    struct Event {
        enum class Kind {
            Bolt,
            Nova,
            Hurt,
            Healed,
            Died,
            Refused,
            Found
        };
        Kind kind = Kind::Bolt;
        glm::vec2 position{0.0f};
        float amount = 0.0f;
        bool mage = false;                                // Whether it's the mage it happened to
        mge::AbilityCheck reason = mge::AbilityCheck::Ok; // Refused
        std::string item{};                               // Found
    };

    class Game {
    public:
        explicit Game(std::uint64_t seed = 1);
        Game(const Game&) = delete;
        Game& operator=(const Game&) = delete;

        // Their data: use()
        mge::AbilitySystem& magic() { return m_magic; }
        mge::ItemSystem& items() { return m_items; }
        void pack(); // What the mage takes along, once the data is there
        void step(const Input& input, float dt);
        Input autopilot(); // What a careful player would do now

        mge::Registry& registry() { return m_world.registry(); }
        mge::Entity mage() const { return m_mage; }
        float value(mge::Entity entity, const char* attribute);
        const std::vector<Bolt>& bolts() const { return m_bolts; }
        const std::vector<Loot>& loot() const { return m_loot; }
        bool use(int slot);  // Drinks what is there, or wears it, or takes it off
        void drop(int slot); // In front of the mage
        std::vector<Event> takeEvents() { return std::exchange(m_events, {}); }
        int wave() const { return m_wave; }
        int kills() const { return m_kills; }
        bool over() { return value(m_mage, "health") <= 0.0f; }

    private:
        mge::Entity spawn(Kind kind, glm::vec2 position);
        void startWave();
        void moveMage(const Input& input, float dt);
        void moveMonsters(float dt);
        void moveBolts(float dt);
        void used(const mge::AbilityEvent& event);
        void bury();
        void leave(const Body& body);
        void pickUp();
        void drinkPotion(const char* item);
        std::vector<mge::Entity> monsters();

        mge::World m_world;
        mge::EventBus m_bus;
        mge::AbilitySystem m_magic{&m_bus};
        mge::ItemSystem m_items{&m_bus};
        mge::Pcg32 m_random;
        mge::Pcg32 m_luck; // Of its own: loot doesn't change where the next wave comes from
        mge::Entity m_mage;
        glm::vec2 m_aim{1.0f, 0.0f};
        std::vector<Bolt> m_bolts;
        std::vector<Loot> m_loot;
        std::vector<Event> m_events;
        int m_wave = 0;
        int m_kills = 0;
    };

} // namespace spell_arena
