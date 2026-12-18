#pragma once

#include <mge/core/ecs/Registry.h>
#include <mge/core/serial/Reflection.h>
#include <mge/net/Replication.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

// net_arena (#376): capsules that move and shoot with hitscan rays, played over the network. The server is
// authoritative and lag-compensates every shot (ReplicationServer::rewind to the shooter's view time), so a
// shot that hit on the shooter's screen hits on the server. Headless: the game rules, a dedicated server and
// bot clients. The program (ArenaApp.cpp) runs them in-process over NetSimulator or over UDP.
namespace arena {

    constexpr float kHalfSize = 15.0f;    // The arena is [-15, 15]² metres
    constexpr float kSpeed = 5.0f;        // m/s
    constexpr float kRadius = 0.45f;      // Capsule radius
    constexpr float kHeight = 1.8f;       // Capsule height (feet at Transform::position)
    constexpr float kEyeHeight = 1.5f;    // Where shots start
    constexpr float kRange = 60.0f;       // Hitscan range
    constexpr double kFireInterval = 0.4; // Seconds between a bot's shots

    // Player input, serialized into the replication input bytes
    struct Input {
        float moveX = 0.0f, moveZ = 0.0f; // Each in [-1, 1]
        float yaw = 0.0f;                 // Radians; 0 looks down +Z
        float pitch = 0.0f;               // Radians; positive looks up
        bool fire = false;
    };
    std::vector<std::uint8_t> encodeInput(const Input& input);
    Input decodeInput(const std::vector<std::uint8_t>& bytes);

    // Moves the player (prediction and server use the same function)
    void applyMovement(mge::Registry& registry, mge::Entity player, const Input& input, float dt);
    glm::vec3 aimDirection(float yaw, float pitch);

    // Distance along the ray to a vertical capsule with its feet at `feet`, or a negative value on a miss
    float rayCapsule(const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& feet);

    class Server {
    public:
        explicit Server(mge::net::Transport& transport, const mge::net::ReplicationConfig& config = {});
        void update(double now, float dt);
        // Rewind targets to the shooter's view time (default). Off = test the shot against the present.
        void setLagCompensation(bool on) { m_lagCompensation = on; }
        std::size_t shots() const { return m_shots; }
        std::size_t hits() const { return m_hits; }
        std::size_t players() const { return m_players.size(); }

    private:
        void fire(mge::Registry& registry, mge::Entity shooter, const Input& input);

        mge::Registry m_registry;
        mge::Reflection m_reflection;
        mge::net::NetServer m_net;
        mge::net::ReplicationServer m_replication;
        std::map<mge::net::ClientId, mge::Entity> m_players;
        bool m_lagCompensation = true;
        std::size_t m_shots = 0, m_hits = 0;
        int m_spawned = 0;
    };

    // A client. Driven by a simple AI (circles around the arena and shoots at the nearest player it sees)
    // unless update() gets a player's input.
    class Bot {
    public:
        Bot(mge::net::Transport& transport, const mge::net::Address& server, std::uint32_t seed,
            const mge::net::ReplicationConfig& config = {});
        void update(double now, float dt, const Input* manual = nullptr);
        bool connected() const;
        mge::Entity self() const { return m_replication.ownedEntity(); }
        std::size_t shots() const { return m_shots; }
        // Shots the server confirmed as hits ("hit" events naming this client as the shooter)
        std::size_t confirmedHits() const { return m_confirmed; }
        // Shots whose ray hit the target where this client drew it
        std::size_t localHits() const { return m_localHits; }
        mge::Registry& registry() { return m_registry; }

    private:
        mge::Registry m_registry;
        mge::Reflection m_reflection;
        mge::net::NetClient m_net;
        mge::net::ReplicationClient m_replication;
        std::uint32_t m_seed;
        double m_nextShot = 0.0;
        double m_time = 0.0;
        std::size_t m_shots = 0, m_confirmed = 0, m_localHits = 0;
    };

} // namespace arena
