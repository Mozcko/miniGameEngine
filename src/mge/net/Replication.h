#pragma once

#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/serial/Reflection.h>
#include <mge/net/Session.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

// Networking (#223), layer 4: replication. The server owns the world; clients mirror it.
//  - Entities with a NetworkId are replicated: the listed reflected components (ADR 0007) are sent in
//  snapshots
//    at `snapshotRate`, delta-compressed per client against the last snapshot that client acknowledged.
//  - Remote entities are drawn `interpolationDelay` in the past, between two snapshots (no snapping at 150 ms
//    and 5 % loss).
//  - The client's own entity (NetworkId::owner == its id) is predicted: inputs are applied locally at once,
//    sent to the server (redundantly, unreliable), applied there with the same function, and on every
//    snapshot the client rewinds to the server state and replays the inputs the server hasn't processed yet.
//  - Events (RPCs): reliable named JSON messages in both directions.
// Inputs are opaque bytes: the game serializes its own input struct.
namespace mge::net {

    struct NetworkId {
        std::uint32_t id = 0;
        ClientId owner = kNoClient; // kNoClient = server-owned
    };

    struct ReplicationConfig {
        std::vector<std::string> components{"Transform"}; // Reflected component names to replicate
        double snapshotRate = 20.0;                       // Snapshots per second
        double interpolationDelay = 0.1;                  // Seconds remote entities lag behind
        int inputRedundancy = 8;                          // Unacked inputs resent in every input message
        std::size_t inputBuffer = 2;                      // Inputs the server queues before applying them
    };

    // Applies one input to the entity it controls (the same function on the server and the predicting client)
    using InputFunction =
        std::function<void(Registry&, Entity, const std::vector<std::uint8_t>& input, float dt)>;
    using EventFunction =
        std::function<void(ClientId from, const std::string& name, const json::Value& data)>;

    class ReplicationServer {
    public:
        ReplicationServer(Registry& registry, const Reflection& reflection, NetServer& server,
                          const ReplicationConfig& config = {});

        // Gives the entity a NetworkId (owner: the client that controls it, or kNoClient)
        void replicate(Entity entity, ClientId owner = kNoClient);
        void setInputFunction(InputFunction fn) { m_input = std::move(fn); }
        void setEventFunction(EventFunction fn) { m_event = std::move(fn); }
        void sendEvent(ClientId to, const std::string& name, const json::Value& data); // kNoClient = everyone

        // Call every fixed step after server.update(): handles session events and inputs (applied with `dt`),
        // and sends snapshots when due. Unhandled session events are returned (connects, disconnects).
        std::vector<NetEvent> update(double now, float dt);
        std::uint32_t tick() const { return m_tick; }
        Entity entityOf(std::uint32_t networkId) const;

    private:
        struct ClientState {
            std::uint32_t ackedTick = 0;  // Latest snapshot the client confirmed (0 = none)
            std::uint32_t lastInput = 0;  // Latest input sequence applied
            std::uint32_t lastQueued = 0; // Latest input sequence received
            // Jitter buffer: inputs are applied one per step (two when it backs up), so the entity moves as
            // smoothly on the server as it did on the client however the packets bunch up
            struct QueuedInput {
                std::uint32_t sequence;
                std::vector<std::uint8_t> data;
                float dt;
            };
            std::deque<QueuedInput> inputs;
            bool started = false;
            std::map<std::uint32_t, std::map<std::uint32_t, json::Value>> sent; // tick → id → components
        };
        void sendSnapshots(double now);
        void handleMessage(ClientId from, const std::vector<std::uint8_t>& data);
        void applyInputs();

        Registry& m_registry;
        const Reflection& m_reflection;
        NetServer& m_server;
        ReplicationConfig m_config;
        InputFunction m_input;
        EventFunction m_event;
        std::uint32_t m_nextId = 1;
        std::uint32_t m_tick = 0;
        double m_lastSnapshot = -1e9;
        std::map<ClientId, ClientState> m_clients;
    };

    class ReplicationClient {
    public:
        ReplicationClient(Registry& registry, const Reflection& reflection, NetClient& client,
                          const ReplicationConfig& config = {});

        void setInputFunction(InputFunction fn) { m_input = std::move(fn); }
        void setEventFunction(EventFunction fn) { m_event = std::move(fn); }
        void sendEvent(const std::string& name, const json::Value& data);

        // Every fixed step, after client.update(): applies the input to the owned entity at once
        // (prediction), queues it for the server, and processes snapshots (with reconciliation). Returns
        // unhandled events.
        std::vector<NetEvent> update(double now, float dt, const std::vector<std::uint8_t>& input = {});
        // Writes interpolated Transforms of remote entities for rendering at time `now` (call before drawing)
        void interpolate(double now);

        Entity entityOf(std::uint32_t networkId) const;
        Entity ownedEntity() const; // The predicted entity, or kNullEntity
        std::size_t entityCount() const { return m_entities.size(); }
        std::uint32_t lastSnapshotTick() const { return m_lastTick; }
        float lastCorrection() const {
            return m_lastCorrection;
        } // Prediction error fixed by the last snapshot (m)

    private:
        struct Sample {
            double time;
            glm::vec3 position;
            glm::quat rotation;
        };
        struct PendingInput {
            std::uint32_t sequence;
            std::vector<std::uint8_t> data;
            float dt;
        };
        void applySnapshot(const json::Value& snapshot, double now);

        Registry& m_registry;
        const Reflection& m_reflection;
        NetClient& m_client;
        ReplicationConfig m_config;
        InputFunction m_input;
        EventFunction m_event;
        std::map<std::uint32_t, Entity> m_entities;
        std::map<std::uint32_t, std::map<std::string, json::Value>> m_baseline; // Last full state per entity
        std::map<std::uint32_t, std::deque<Sample>> m_samples;                  // Remote Transforms over time
        std::deque<PendingInput> m_pending;
        std::uint32_t m_nextInput = 1;
        std::uint32_t m_lastTick = 0;
        float m_lastCorrection = 0.0f;
        // Playback clock for remote entities: advances with our time, speeds up or slows down by at most 10 %
        // to stay interpolationDelay behind the newest snapshot (no jumps from network jitter)
        double m_latestServerTime = 0.0, m_latestArrival = 0.0;
        double m_renderTime = 0.0, m_lastInterpolate = 0.0;
        bool m_haveClock = false;
    };

} // namespace mge::net
