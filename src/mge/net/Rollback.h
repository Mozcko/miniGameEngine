#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <vector>

// Networking (#223), rollback (GGPO-style) for fighting and action games. Every peer runs the whole
// deterministic simulation on the engine's fixed step. Local inputs are delayed by `inputDelay` frames and
// sent to the other peers; missing remote inputs are predicted (the player's last known input). When a real
// input arrives that differs from the prediction, the session restores the saved state of that frame and
// resimulates up to the present – so the game never waits for the network unless it is more than
// `maxRollback` frames ahead of the slowest peer.
//
// Transport-agnostic: messages() returns what to send (to every other peer, unreliable – each message repeats
// the unacknowledged inputs), receive() takes what a peer sent. Game state is opaque bytes (save / load),
// e.g. saveScene + encodeBinary, or a memcpy of a POD struct.
namespace mge::net {

    using RollbackInput = std::vector<std::uint8_t>;

    struct RollbackCallbacks {
        std::function<std::vector<std::uint8_t>()> save;
        std::function<void(const std::vector<std::uint8_t>& state)> load;
        // One simulation frame with every player's input (index = player)
        std::function<void(const std::vector<RollbackInput>& inputs)> advance;
    };

    struct RollbackConfig {
        int players = 2;
        int localPlayer = 0;
        int inputDelay = 2;  // Frames between pressing and the input taking effect (hides latency)
        int maxRollback = 8; // Frames of prediction allowed; beyond, advance() stalls
    };

    struct RollbackStats {
        std::uint64_t rollbacks = 0; // Mispredictions corrected
        std::uint64_t framesResimulated = 0;
        std::uint64_t stalls = 0; // advance() calls that waited for remote inputs
        int maxRollbackSeen = 0;
    };

    class RollbackSession {
    public:
        RollbackSession(const RollbackConfig& config, RollbackCallbacks callbacks);

        // Once per fixed step with the local player's input. Returns false (and does nothing) when too far
        // ahead of a remote peer – call again next step.
        bool advance(const RollbackInput& localInput);
        // Applies a pending correction without advancing (e.g. at the end of a match); true when every input
        // up to the current frame is known
        bool synchronize();
        // Messages for the other peers (send each unreliable)
        std::vector<std::vector<std::uint8_t>> messages();
        // A message from a peer
        void receive(const std::vector<std::uint8_t>& message);

        int frame() const { return m_frame; }              // Frames simulated
        int confirmedFrame() const { return m_confirmed; } // Every input known up to here
        const RollbackStats& stats() const { return m_stats; }

    private:
        const RollbackInput& inputFor(int player, int frame);
        void rollbackTo(int frame);

        RollbackConfig m_config;
        RollbackCallbacks m_callbacks;
        int m_frame = 0;
        int m_confirmed = -1;
        std::vector<std::map<int, RollbackInput>> m_inputs;    // [player][frame] confirmed inputs
        std::vector<std::map<int, RollbackInput>> m_predicted; // [player][frame] what we simulated with
        std::vector<int> m_lastReceived;                       // Per player: newest frame with a real input
        std::vector<int> m_peerAck;                            // Per player: newest of our frames they have
        std::map<int, std::vector<std::uint8_t>> m_states;     // State at the start of each frame
        int m_earliestMismatch = -1;
        RollbackStats m_stats;
        RollbackInput m_empty;
    };

} // namespace mge::net
