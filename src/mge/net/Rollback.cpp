#include <mge/net/Rollback.h>

#include <algorithm>

namespace mge::net {

    namespace {
        constexpr int kMaxInputsPerMessage = 32;

        void putI32(std::vector<std::uint8_t>& out, std::int32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(std::uint32_t(v) >> (8 * i)));
        }
        std::int32_t getI32(const std::uint8_t* p) {
            return std::int32_t(std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
                                (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24));
        }
    } // namespace

    RollbackSession::RollbackSession(const RollbackConfig& config, RollbackCallbacks callbacks)
        : m_config(config), m_callbacks(std::move(callbacks)) {
        m_config.players = std::clamp(m_config.players, 1, 255);
        m_config.localPlayer = std::clamp(m_config.localPlayer, 0, m_config.players - 1);
        m_config.inputDelay = std::max(m_config.inputDelay, 0);
        m_config.maxRollback = std::max(m_config.maxRollback, 1);
        m_inputs.resize(std::size_t(m_config.players));
        m_predicted.resize(std::size_t(m_config.players));
        m_lastReceived.assign(std::size_t(m_config.players), -1);
        m_peerAck.assign(std::size_t(m_config.players), -1);
        // The first inputDelay frames of every player are empty and known
        for (int p = 0; p < m_config.players; ++p)
            for (int f = 0; f < m_config.inputDelay; ++f) m_inputs[std::size_t(p)][f] = {};
        for (int p = 0; p < m_config.players; ++p) m_lastReceived[std::size_t(p)] = m_config.inputDelay - 1;
    }

    const RollbackInput& RollbackSession::inputFor(int player, int frame) {
        const std::map<int, RollbackInput>& known = m_inputs[std::size_t(player)];
        if (const auto it = known.find(frame); it != known.end()) return it->second;
        // Prediction: the player's newest known input before this frame
        auto it = known.upper_bound(frame);
        if (it == known.begin()) return m_empty;
        return std::prev(it)->second;
    }

    bool RollbackSession::advance(const RollbackInput& localInput) {
        const std::size_t local = std::size_t(m_config.localPlayer);
        // Too far ahead of someone: wait for their inputs
        for (int p = 0; p < m_config.players; ++p)
            if (p != m_config.localPlayer &&
                m_frame - m_lastReceived[std::size_t(p)] > m_config.maxRollback) {
                ++m_stats.stalls;
                return false;
            }
        m_inputs[local][m_frame + m_config.inputDelay] = localInput;
        m_lastReceived[local] = m_frame + m_config.inputDelay;

        if (m_earliestMismatch >= 0 && m_earliestMismatch < m_frame) rollbackTo(m_earliestMismatch);
        m_earliestMismatch = -1;

        // Simulate this frame
        m_states[m_frame] = m_callbacks.save ? m_callbacks.save() : std::vector<std::uint8_t>{};
        std::vector<RollbackInput> inputs(std::size_t(m_config.players));
        for (int p = 0; p < m_config.players; ++p) {
            inputs[std::size_t(p)] = inputFor(p, m_frame);
            m_predicted[std::size_t(p)][m_frame] = inputs[std::size_t(p)];
        }
        if (m_callbacks.advance) m_callbacks.advance(inputs);
        ++m_frame;

        // Every input known up to here: forget older states and predictions
        int confirmed = m_frame - 1;
        for (int p = 0; p < m_config.players; ++p)
            confirmed = std::min(confirmed, m_lastReceived[std::size_t(p)]);
        m_confirmed = confirmed;
        const int keep = confirmed - 1;
        m_states.erase(m_states.begin(), m_states.lower_bound(keep));
        for (auto& predicted : m_predicted) predicted.erase(predicted.begin(), predicted.lower_bound(keep));
        int minAck = m_frame;
        for (int p = 0; p < m_config.players; ++p)
            if (p != m_config.localPlayer) minAck = std::min(minAck, m_peerAck[std::size_t(p)]);
        for (int p = 0; p < m_config.players; ++p) {
            // Keep the newest input before `keep` (predictions start from it)
            auto& inputs2 = m_inputs[std::size_t(p)];
            const int limit = p == m_config.localPlayer ? std::min(keep, minAck) : keep;
            auto end = inputs2.lower_bound(limit);
            if (end != inputs2.begin()) inputs2.erase(inputs2.begin(), std::prev(end));
        }
        return true;
    }

    bool RollbackSession::synchronize() {
        if (m_earliestMismatch >= 0 && m_earliestMismatch < m_frame) rollbackTo(m_earliestMismatch);
        m_earliestMismatch = -1;
        int confirmed = m_frame - 1;
        for (int p = 0; p < m_config.players; ++p)
            confirmed = std::min(confirmed, m_lastReceived[std::size_t(p)]);
        m_confirmed = confirmed;
        return confirmed >= m_frame - 1;
    }

    void RollbackSession::rollbackTo(int frame) {
        const auto state = m_states.find(frame);
        if (state == m_states.end()) return; // Too old (shouldn't happen within maxRollback)
        ++m_stats.rollbacks;
        m_stats.maxRollbackSeen = std::max(m_stats.maxRollbackSeen, m_frame - frame);
        if (m_callbacks.load) m_callbacks.load(state->second);
        for (int f = frame; f < m_frame; ++f) {
            if (f != frame) m_states[f] = m_callbacks.save ? m_callbacks.save() : std::vector<std::uint8_t>{};
            std::vector<RollbackInput> inputs(std::size_t(m_config.players));
            for (int p = 0; p < m_config.players; ++p) {
                inputs[std::size_t(p)] = inputFor(p, f);
                m_predicted[std::size_t(p)][f] = inputs[std::size_t(p)];
            }
            if (m_callbacks.advance) m_callbacks.advance(inputs);
            ++m_stats.framesResimulated;
        }
    }

    std::vector<std::vector<std::uint8_t>> RollbackSession::messages() {
        // [player u8][acks: players × i32][first frame i32][count u8][count × (size u8, bytes)]
        const std::size_t local = std::size_t(m_config.localPlayer);
        int minAck = m_lastReceived[local];
        for (int p = 0; p < m_config.players; ++p)
            if (p != m_config.localPlayer) minAck = std::min(minAck, m_peerAck[std::size_t(p)]);
        const std::map<int, RollbackInput>& mine = m_inputs[local];
        auto it = mine.upper_bound(minAck);
        std::vector<std::uint8_t> message;
        message.push_back(std::uint8_t(m_config.localPlayer));
        for (int p = 0; p < m_config.players; ++p) putI32(message, m_lastReceived[std::size_t(p)]);
        putI32(message, it == mine.end() ? m_lastReceived[local] + 1 : it->first);
        const std::size_t countAt = message.size();
        message.push_back(0);
        for (int n = 0; it != mine.end() && n < kMaxInputsPerMessage; ++it, ++n) {
            message.push_back(std::uint8_t(std::min<std::size_t>(it->second.size(), 255)));
            message.insert(message.end(), it->second.begin(),
                           it->second.begin() +
                               std::ptrdiff_t(std::min<std::size_t>(it->second.size(), 255)));
            ++message[countAt];
        }
        return {message};
    }

    void RollbackSession::receive(const std::vector<std::uint8_t>& message) {
        const std::size_t header = 1 + 4 * std::size_t(m_config.players) + 4 + 1;
        if (message.size() < header) return;
        const int player = message[0];
        if (player >= m_config.players || player == m_config.localPlayer) return;
        // Their ack of our inputs
        const int ack = getI32(message.data() + 1 + 4 * std::size_t(m_config.localPlayer));
        m_peerAck[std::size_t(player)] = std::max(m_peerAck[std::size_t(player)], ack);
        int frame = getI32(message.data() + 1 + 4 * std::size_t(m_config.players));
        const int count = message[header - 1];
        std::size_t offset = header;
        std::map<int, RollbackInput>& known = m_inputs[std::size_t(player)];
        for (int i = 0; i < count; ++i, ++frame) {
            if (offset >= message.size()) return;
            const std::size_t size = message[offset++];
            if (offset + size > message.size()) return;
            RollbackInput input(message.begin() + std::ptrdiff_t(offset),
                                message.begin() + std::ptrdiff_t(offset + size));
            offset += size;
            if (frame <= m_lastReceived[std::size_t(player)] && known.count(frame))
                continue;                                                   // Already have it
            if (frame != m_lastReceived[std::size_t(player)] + 1) continue; // Keep them contiguous
            // Was it simulated with a different prediction?
            const auto predicted = m_predicted[std::size_t(player)].find(frame);
            if (frame < m_frame && predicted != m_predicted[std::size_t(player)].end() &&
                predicted->second != input)
                m_earliestMismatch = m_earliestMismatch < 0 ? frame : std::min(m_earliestMismatch, frame);
            known[frame] = std::move(input);
            m_lastReceived[std::size_t(player)] = frame;
        }
    }

} // namespace mge::net
