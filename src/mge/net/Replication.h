#pragma once

#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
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
        // Interest management (#374, server side only): sent to every client whatever the distance (game
        // state, scoreboards)
        bool alwaysRelevant = false;
        // Relevance radius for this entity (its class: a mountain is seen from further than a coin); 0 =
        // ReplicationConfig::interestRadius
        float relevanceRadius = 0.0f;
    };

    struct ReplicationConfig {
        std::vector<std::string> components{"Transform"}; // Reflected component names to replicate
        double snapshotRate = 20.0;                       // Snapshots per second
        double interpolationDelay = 0.1;                  // Seconds remote entities lag behind
        int inputRedundancy = 8;                          // Unacked inputs resent in every input message
        std::size_t inputBuffer = 2;                      // Inputs the server queues before applying them
        // Interest management (#374). With interestRadius > 0 a client only receives the entities within that
        // distance of its focus (its owned entity's Transform, or setFocus), its own entities and the
        // alwaysRelevant ones; entities leaving the area are destroyed on the client, entering ones arrive in
        // full. 0 = every entity is relevant to every client.
        float interestRadius = 0.0f;
        float interestCellSize = 32.0f; // Spatial grid cell (world units) used to find the nearby entities
        // Per-client bytes per snapshot (0 = unlimited). Changed entities are sent in priority order: each
        // accumulates priority with the time since it was last sent, faster when close to the focus; the
        // client's own entities go first. Entities left out keep their old state on the client.
        std::size_t snapshotByteBudget = 0;
        // Compact Transforms (#375): position quantized inside a world cell of compactCellSize (16-bit cell
        // coordinates + compactPositionBits per axis), smallest-three rotation, scale omitted when 1. Other
        // components stay binary JSON. Server and client must use the same settings.
        bool compactTransforms = false;
        float compactCellSize = 64.0f;
        int compactPositionBits = 18; // 64 m / 2^18 ≈ 0.24 mm steps
        // Lag compensation (#376): seconds of Transform history the server keeps for rewind()
        double historySeconds = 1.0;
    };

    // Per-client bandwidth over the last full second (#375)
    struct ReplicationBandwidth {
        double downBytesPerSecond = 0.0; // Snapshots sent to the client
        double upBytesPerSecond = 0.0;   // Inputs, acks and events received from it
        // Snapshot bytes per replicated component (encoded value and name)
        std::map<std::string, double> componentBytesPerSecond;
    };

    // The compact Transform encoding (ReplicationConfig::compactTransforms), as raw bytes
    std::string encodeCompactTransform(const Transform& transform, float cellSize, int positionBits);
    bool decodeCompactTransform(const std::string& bytes, float cellSize, int positionBits, Transform& out);

    // Per-client replication numbers from the last snapshot (#374)
    struct ReplicationClientStats {
        std::size_t relevant = 0;      // Entities relevant to the client
        std::size_t changed = 0;       // Relevant entities whose state differs from what the client has
        std::size_t sent = 0;          // Entities sent (≤ changed: the rest waits for the budget)
        std::size_t snapshotBytes = 0; // Bytes of the last snapshot (all parts, message kind byte included)
        std::uint64_t totalBytes = 0;  // Snapshot bytes since the client connected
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
        // Interest centre of a client instead of its owned entity (spectators, cameras); clearFocus reverts
        void setFocus(ClientId client, const glm::vec3& position);
        void clearFocus(ClientId client);
        // Numbers of the client's last snapshot (zeros for an unknown client)
        ReplicationClientStats clientStats(ClientId client) const;
        // Bandwidth of every connected client (#375)
        std::map<ClientId, ReplicationBandwidth> stats() const;

        // Lag compensation (#376). Every input carries the server time the client was showing remote entities
        // at (its interpolation time); while the InputFunction runs, viewTime(client) is that of the input
        // being applied (otherwise the latest one). Typical hit check inside the InputFunction:
        //     server.rewind(server.viewTime(owner), owner); hit = raycast(...); server.restore();
        double viewTime(ClientId client) const;
        // Moves every replicated Transform (except the entities `except` owns) to where it was at serverTime,
        // interpolated from the history (clamped to the kept window); restore() puts them back. Not nestable.
        void rewind(double serverTime, ClientId except = kNoClient);
        void restore();
        double historyStart() const { return m_history.empty() ? 0.0 : m_history.front().time; }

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
                double viewTime;
            };
            std::deque<QueuedInput> inputs;
            double viewTime = 0.0; // #376
            bool started = false;
            std::map<std::uint32_t, std::map<std::uint32_t, json::Value>> sent; // tick → id → components
            bool hasFocus = false;                                              // setFocus
            glm::vec3 focus{0.0f};
            std::map<std::uint32_t, float> priority; // Network id → accumulated priority (#374)
            ReplicationClientStats stats;
            // Bandwidth window (#375)
            double windowStart = -1.0;
            std::uint64_t windowDown = 0, windowUp = 0;
            std::map<std::string, std::uint64_t> windowComponents;
            ReplicationBandwidth bandwidth;
        };
        void sendSnapshots(double now);
        void recordHistory(double now);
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
        double m_previousSnapshot = 0.0; // For priority accumulation
        // Transform history (#376): one frame per update, entries sorted by network id
        struct HistoryFrame {
            double time;
            std::vector<std::pair<std::uint32_t, Transform>> transforms;
        };
        std::deque<HistoryFrame> m_history;
        std::vector<std::pair<Entity, Transform>> m_rewound; // Current Transforms saved by rewind()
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
            double viewTime; // Interpolation time when it was made (#376)
        };
        void applySnapshot(const json::Value& snapshot, double now);
        void loadComponent(Entity entity, const std::string& name, const json::Value& value,
                           const SerialContext& ctx);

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
