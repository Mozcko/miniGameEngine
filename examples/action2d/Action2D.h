#pragma once

#include <mge/core/Json.h>
#include <mge/physics/KinematicController2D.h>
#include <mge/physics/TileCollision2D.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// action2d (#226): the game logic of the 2D action-platformer vertical slice, headless and deterministic.
// Five code-built rooms connected by edge exits, a dash ability that opens a gate, walkers, flyers, a
// mini-boss, save points and save files. World units are tiles (y down); one room is 32 × 18 tiles.
namespace action2d {

    inline constexpr int kRoomWidth = 32;
    inline constexpr int kRoomHeight = 18;
    inline constexpr int kRoomCount = 5;
    inline constexpr int kMaxHealth = 5;
    inline constexpr int kSaveVersion = 1;

    enum class Tile : std::uint8_t {
        Empty,
        Solid,
        OneWay,
        Gate
    };

    struct Exit {
        int side = 1;   // -1 left edge, 1 right edge
        int rowMin = 0; // Open rows of the edge
        int rowMax = 0;
        int room = 0; // Target room (entered on the opposite edge, same height)
    };

    struct Room {
        std::string name;
        std::array<std::string, kRoomHeight> rows;
        std::vector<Exit> exits;
        glm::vec2 spawn{-1.0f};                          // 'P'
        std::vector<glm::vec2> savePoints;               // 'S' (tile centres)
        std::vector<glm::vec2> dashPickups;              // 'A'
        std::vector<std::pair<char, glm::vec2>> enemies; // 'w' walker, 'f' flyer, 'B' boss (tile centres)
        Tile tile(int x, int y, bool hasDash) const;
    };

    // The five rooms: Start, Hall, Shrine, Cave, Arena
    const std::array<Room, kRoomCount>& rooms();

    enum class EnemyKind : std::uint8_t {
        Walker,
        Flyer,
        Boss
    };

    struct Enemy {
        EnemyKind kind = EnemyKind::Walker;
        glm::vec2 position{0.0f}; // Box top-left
        glm::vec2 size{0.8f};
        glm::vec2 velocity{0.0f};
        int health = 1;
        int direction = -1;
        float timer = 0.0f; // Behaviour timer (boss jumps, flyer bobbing)
        float hurt = 0.0f;  // Flash after a hit
        glm::vec2 home{0.0f};
        bool alive() const { return health > 0; }
        glm::vec2 center() const { return position + size * 0.5f; }
    };

    struct Input {
        float move = 0.0f;
        bool jump = false;     // Held
        bool dash = false;     // Held
        bool attack = false;   // Pressed this step
        bool interact = false; // Pressed this step (save points)
    };

    enum class EventKind : std::uint8_t {
        Hit,
        EnemyKilled,
        PlayerHurt,
        PlayerDied,
        Dash,
        GotDash,
        Saved,
        RoomChanged,
        BossDefeated,
        Jump,
        Land
    };
    struct Event {
        EventKind kind;
        glm::vec2 position{0.0f};
    };

    // What a save file stores
    struct SaveState {
        int room = 0;
        glm::vec2 position{0.0f};
        bool hasDash = false;
        bool bossDefeated = false;
        std::array<bool, kRoomCount> visited{};
        mge::json::Value toJson() const;
        static bool fromJson(const mge::json::Value& value, SaveState& out);
    };

    class Game {
    public:
        static constexpr float kStep = 1.0f / 60.0f;

        Game();
        // Fixed step (kStep); events of the step are appended to events()
        void step(const Input& input);

        int room() const { return m_room; }
        const Room& currentRoom() const { return rooms()[std::size_t(m_room)]; }
        const mge::KinematicController2D& player() const { return m_player; }
        int health() const { return m_health; }
        bool hasDash() const { return m_hasDash; }
        bool bossDefeated() const { return m_bossDefeated; }
        bool dead() const { return m_health <= 0; }
        bool attacking() const { return m_attackTime > 0.0f; }
        mge::Rect2 attackBox() const;
        float invulnerable() const { return m_invulnerable; }
        const std::vector<Enemy>& enemies() const { return m_enemies; }
        const std::array<bool, kRoomCount>& visited() const { return m_visited; }
        bool nearSavePoint() const;
        bool dashPickupPresent() const { return !m_hasDash && !currentRoom().dashPickups.empty(); }

        std::vector<Event>& events() { return m_events; }
        const mge::TileCollisionMap& collision() const { return m_collision; }

        // Saving happens at save points (interact) and writes the file given to setSaveFile
        void setSaveFile(std::filesystem::path path) { m_saveFile = std::move(path); }
        SaveState saveState() const;
        void restore(const SaveState& state); // Full health, enemies of the room respawned
        bool saveToFile(std::string* error = nullptr) const;
        bool loadFromFile(std::string* error = nullptr);

        // Testing / debugging
        void teleport(int room, const glm::vec2& position);
        void setHasDash(bool has) {
            m_hasDash = has;
            applyAbilities();
        }

    private:
        void enterRoom(int room, const glm::vec2& position);
        void spawnEnemies();
        void applyAbilities();
        void updateEnemies();
        void hurtPlayer(int damage, float fromX);
        void checkExits();

        int m_room = 0;
        mge::KinematicController2D m_player;
        mge::TileCollisionMap m_collision;
        std::vector<Enemy> m_enemies;
        std::vector<Event> m_events;
        std::array<bool, kRoomCount> m_visited{};
        int m_health = kMaxHealth;
        bool m_hasDash = false;
        bool m_bossDefeated = false;
        float m_attackTime = 0.0f;
        float m_attackCooldown = 0.0f;
        float m_invulnerable = 0.0f;
        bool m_wasGrounded = true;
        std::filesystem::path m_saveFile;
    };

} // namespace action2d
