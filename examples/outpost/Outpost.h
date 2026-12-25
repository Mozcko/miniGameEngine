#pragma once

#include <mge/core/Random.h>
#include <mge/core/ecs/World.h>
#include <mge/gameplay/FogOfWar.h>
#include <mge/gameplay/GroupOrders.h>
#include <mge/gameplay/Selection.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// The rules of Outpost (#517), headless and deterministic: a base that trains soldiers, and three towers of
// the enemy, somewhere in the fog, that send raids. A cell is a metre; everything happens on the x/z plane.
namespace outpost {

    inline constexpr int kSize = 64;
    inline constexpr int kPlayer = 0, kEnemy = 1; // Teams
    inline constexpr std::size_t kMostSoldiers = 40;

    enum class Kind : std::uint8_t {
        Soldier,
        Tower, // Shoots, and doesn't move
        Base
    };

    // Component, next to a Transform, a Selectable (with the team) and a FogViewer
    struct Fighter {
        Kind kind = Kind::Soldier;
        float health = 10.0f, most = 10.0f;
        float range = 6.0f, damage = 1.0f;
        float reload = 0.8f, wait = 0.0f; // Seconds between shots, and until the next one
        mge::Entity target;
        float yaw = 0.0f; // Where it looks
    };

    struct Shot {
        glm::vec3 from, to;
        int team;
        bool kills;
    };

    class Game {
    public:
        explicit Game(std::uint32_t seed = 7);
        Game(const Game&) = delete;
        Game& operator=(const Game&) = delete;

        void step(float dt);
        // Plays for the player: gathers soldiers and goes from tower to tower
        void autopilot();

        mge::Registry& registry() { return m_world.registry(); }
        mge::GroupOrders& orders() { return m_orders; }
        mge::FogOfWar& fog() { return m_fog; }

        const std::vector<glm::ivec2>& rocks() const { return m_rocks; }
        mge::Entity base() const { return m_base; }
        const std::vector<mge::Entity>& towers() const { return m_towers; } // Those that stand
        std::vector<mge::Entity> soldiers(int team);
        // Enemies only while one of ours sees them (towers that were seen stay on the map)
        bool seen(mge::Entity entity);
        std::vector<Shot> takeShots(); // Since the last call

        float time() const { return m_time; }
        int kills() const { return m_kills; }
        bool won() const { return m_towers.empty(); }
        bool lost() { return !registry().has<Fighter>(m_base); }

    private:
        mge::Entity add(Kind kind, int team, glm::vec2 at);
        void train(int team, glm::vec2 around, int count);
        void fight(float dt);
        mge::Entity closestEnemy(mge::Entity entity);

        mge::World m_world;
        mge::FogOfWar m_fog;
        mge::GroupOrders m_orders;
        mge::Pcg32 m_random;
        std::vector<glm::ivec2> m_rocks;
        mge::Entity m_base;
        std::vector<mge::Entity> m_towers;
        std::vector<Shot> m_shots;
        float m_time = 0.0f, m_training = 0.0f, m_raid = 0.0f, m_thinking = 0.0f;
        std::size_t m_raids = 0;
        int m_kills = 0;
    };

} // namespace outpost
