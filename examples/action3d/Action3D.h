#pragma once

#include <mge/core/Json.h>
#include <mge/core/nav/NavMesh.h>
#include <mge/physics/MeshCollider.h>
#include <mge/procgen/MeshData.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// action3d (#225): the rules of the third-person action vertical slice, headless and deterministic – a
// dungeon room (mesh collision + navmesh), stamina-gated light / heavy attacks, a dodge roll with i-frames,
// skeletons that patrol, notice, chase along the navmesh and attack in windows, a bonfire checkpoint that
// respawns them, and the corpse run: dying drops your souls where you fell, touching the drop recovers them,
// dying again loses them. Units are metres, y up; the player's position is the capsule's feet.
namespace action3d {

    // Timings shared with the animation clips of the view (they are the clips' event times)
    struct Rules {
        float maxHealth = 100.0f;
        float maxStamina = 100.0f;
        float staminaRegen = 40.0f; // Per second, after staminaDelay without spending
        float staminaDelay = 0.6f;
        float runSpeed = 5.0f;
        // Light attack: cost, duration, hit window, damage, reach
        float lightCost = 15.0f, lightTime = 0.55f, lightHitStart = 0.15f, lightHitEnd = 0.3f,
              lightDamage = 20.0f;
        float heavyCost = 35.0f, heavyTime = 1.0f, heavyHitStart = 0.45f, heavyHitEnd = 0.65f,
              heavyDamage = 45.0f;
        float attackReach = 2.2f;
        float attackConeDegrees = 140.0f;
        // Roll: cost, duration, i-frames window, speed
        float rollCost = 20.0f, rollTime = 0.6f, rollIFrameStart = 0.05f, rollIFrameEnd = 0.45f,
              rollSpeed = 8.0f;
        float hitStunTime = 0.4f;
        // Skeletons
        float enemyHealth = 60.0f;
        float enemySpeed = 2.6f;
        float enemyNoticeTime = 0.5f; // "!" before chasing
        float enemyAttackRange = 1.7f;
        float enemyWindup = 0.7f, enemyActive = 0.2f,
              enemyRecover = 0.9f; // The player's window is the recovery
        float enemyDamage = 25.0f;
        float enemyStagger = 0.5f; // Heavy hits interrupt
        int soulsPerKill = 50;
        float bonfireRadius = 2.0f;
        float dropRadius = 1.2f;
    };

    enum class PlayerAction : std::uint8_t {
        Move,
        Roll,
        LightAttack,
        HeavyAttack,
        Hit,
        Dead
    };
    enum class EnemyState : std::uint8_t {
        Patrol,
        Notice,
        Chase,
        Windup,
        Strike,
        Recover,
        Stagger,
        Dead
    };

    struct Box {
        glm::vec3 center{0.0f};
        glm::vec3 size{1.0f};
        glm::vec4 color{1.0f};
    };

    // The dungeon room: floor, walls, pillars (boxes) → collision mesh and navmesh
    struct Arena {
        std::vector<Box> boxes;
        glm::vec3 bonfire{0.0f, 0.0f, 8.0f};
        glm::vec3 playerStart{0.0f, 0.0f, 6.5f};
        struct Spawn {
            glm::vec3 position;
            std::vector<glm::vec3> patrol;
        };
        std::vector<Spawn> enemies;
        mge::MeshData mesh; // Every box (for rendering and collision)
        mge::MeshCollider collider;
        mge::NavMesh navmesh;
        static Arena dungeon();
    };

    struct Input {
        glm::vec2 move{0.0f}; // World xz direction (camera-relative, from the game), length ≤ 1
        bool light = false;   // Pressed this step
        bool heavy = false;
        bool roll = false;
        bool interact = false; // Rest at the bonfire
    };

    struct Enemy {
        glm::vec3 position{0.0f};
        float yaw = 0.0f; // Radians, 0 = facing +z
        float health = 0.0f;
        EnemyState state = EnemyState::Patrol;
        float timer = 0.0f;
        int patrolIndex = 0;
        bool struck = false; // This strike already hit
        std::vector<glm::vec3> path;
        float repath = 0.0f;
        glm::vec3 lastSeen{0.0f};
        float memory = 0.0f;
        bool alive() const { return state != EnemyState::Dead; }
        glm::vec3 forward() const { return {std::sin(yaw), 0.0f, std::cos(yaw)}; }
    };

    struct SoulDrop {
        bool active = false;
        glm::vec3 position{0.0f};
        int amount = 0;
    };

    enum class EventKind : std::uint8_t {
        PlayerHit,
        PlayerDied,
        Rolled,
        Attack,
        EnemyHit,
        EnemyStaggered,
        EnemyNoticed,
        EnemyKilled,
        Rested,
        SoulsRecovered,
        SoulsLost,
        Respawned,
        NotEnoughStamina
    };
    struct Event {
        EventKind kind;
        glm::vec3 position{0.0f};
        int value = 0;
    };

    struct SaveState {
        int souls = 0;
        SoulDrop drop;
        bool rested = false;
        mge::json::Value toJson() const;
        static bool fromJson(const mge::json::Value& value, SaveState& out);
    };

    class Game {
    public:
        static constexpr float kStep = 1.0f / 60.0f;
        Rules rules;

        Game();
        void step(const Input& input);

        const Arena& arena() const { return m_arena; }
        glm::vec3 playerPosition() const { return m_position; }
        float playerYaw() const { return m_yaw; }
        float health() const { return m_health; }
        float stamina() const { return m_stamina; }
        int souls() const { return m_souls; }
        const SoulDrop& drop() const { return m_drop; }
        PlayerAction action() const { return m_action; }
        float actionTime() const { return m_actionTime; } // Seconds into the current action
        bool invulnerable() const;
        bool dead() const { return m_action == PlayerAction::Dead; }
        bool nearBonfire() const;
        const std::vector<Enemy>& enemies() const { return m_enemies; }
        // The closest living enemy within range in front (lock-on target), or -1
        int lockOnCandidate(float range = 12.0f) const;
        std::vector<Event>& events() { return m_events; }

        // Death: respawn at the bonfire with full health and the skeletons back (call after the death screen)
        void respawn();
        void setSaveFile(std::filesystem::path path) { m_saveFile = std::move(path); }
        SaveState saveState() const;
        bool loadFromFile(std::string* error = nullptr);

        // Tests
        void setPlayer(const glm::vec3& position, float yaw);
        void setStamina(float stamina) { m_stamina = stamina; }
        void setHealth(float health) { m_health = health; }
        Enemy& enemy(std::size_t i) { return m_enemies[i]; }

    private:
        void spawnEnemies();
        void updatePlayer(const Input& input);
        void updateEnemy(Enemy& e);
        void hitPlayer(float damage, const glm::vec3& from);
        bool spend(float cost);
        void moveCapsule(glm::vec3& feet, const glm::vec3& delta, float radius, bool& grounded) const;

        Arena m_arena;
        glm::vec3 m_position{0.0f};
        float m_yaw = 3.14159265f;
        float m_verticalSpeed = 0.0f;
        bool m_grounded = true;
        float m_health = 100.0f;
        float m_stamina = 100.0f;
        float m_staminaCooldown = 0.0f;
        PlayerAction m_action = PlayerAction::Move;
        float m_actionTime = 0.0f;
        glm::vec2 m_rollDirection{0.0f};
        std::vector<bool> m_hitThisSwing;
        int m_souls = 0;
        SoulDrop m_drop;
        bool m_rested = false;
        std::vector<Enemy> m_enemies;
        std::vector<Event> m_events;
        std::filesystem::path m_saveFile;
    };

    // Saves at the bonfire use this version
    inline constexpr int kSaveVersion = 1;

} // namespace action3d
