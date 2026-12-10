#include <mge/net/Connection.h>

#include <algorithm>
#include <cstring>

namespace mge::net {

    namespace {
        // Header: sequence u16, ack u16, ackBits u32, message count u8
        constexpr std::size_t kHeader = 2 + 2 + 4 + 1;
        constexpr std::size_t kSentHistory = 256;

        void put16(std::vector<std::uint8_t>& out, std::uint16_t v) {
            out.push_back(std::uint8_t(v));
            out.push_back(std::uint8_t(v >> 8));
        }
        void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
        }
        std::uint16_t get16(const std::uint8_t* p) {
            return std::uint16_t(p[0] | (p[1] << 8));
        }
        std::uint32_t get32(const std::uint8_t* p) {
            return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
                   (std::uint32_t(p[3]) << 24);
        }
    } // namespace

    bool Connection::send(Channel channel, const std::uint8_t* data, std::size_t size) {
        if (size > kMaxMessage) return false;
        if (channel == Channel::Unreliable) {
            m_unreliableOut.emplace_back(data, data + size);
            return true;
        }
        if (m_reliableOut.size() >= kMaxReliablePending) return false;
        m_reliableOut.push_back(Outgoing{m_nextReliableId++, std::vector<std::uint8_t>(data, data + size)});
        return true;
    }

    double Connection::resendDelay() const {
        // A little over one round trip, never faster than 50 ms
        return std::max(0.05, double(m_stats.rttMs) * 1.25 / 1000.0);
    }

    std::vector<std::uint8_t> Connection::buildPacket(double now, std::size_t budget, bool keepAlive) {
        // Reliable messages due for a (re)send, oldest first
        std::vector<Outgoing*> reliable;
        std::size_t size = kHeader;
        for (Outgoing& o : m_reliableOut) {
            if (o.lastSent >= 0.0 && now - o.lastSent < resendDelay()) continue;
            const std::size_t cost = 1 + 2 + 2 + o.data.size();
            if (size + cost > budget || reliable.size() >= 255) break;
            reliable.push_back(&o);
            size += cost;
        }
        std::size_t unreliableCount = 0;
        for (const auto& u : m_unreliableOut) {
            const std::size_t cost = 1 + 2 + u.size();
            if (size + cost > budget || reliable.size() + unreliableCount >= 255) break;
            size += cost;
            ++unreliableCount;
        }
        if (reliable.empty() && unreliableCount == 0 && !m_ackOwed && !keepAlive) return {};

        std::vector<std::uint8_t> out;
        out.reserve(size);
        const std::uint16_t sequence = m_nextSequence++;
        put16(out, sequence);
        put16(out, m_remoteSequence);
        put32(out, m_receivedBits);
        out.push_back(std::uint8_t(reliable.size() + unreliableCount));
        SentPacket record{now, {}, false};
        for (Outgoing* o : reliable) {
            out.push_back(std::uint8_t(Channel::Reliable));
            put16(out, std::uint16_t(o->data.size()));
            put16(out, o->id);
            out.insert(out.end(), o->data.begin(), o->data.end());
            if (o->lastSent >= 0.0) ++m_stats.messagesResent;
            o->lastSent = now;
            record.reliableIds.push_back(o->id);
        }
        for (std::size_t i = 0; i < unreliableCount; ++i) {
            const std::vector<std::uint8_t>& u = m_unreliableOut.front();
            out.push_back(std::uint8_t(Channel::Unreliable));
            put16(out, std::uint16_t(u.size()));
            out.insert(out.end(), u.begin(), u.end());
            m_unreliableOut.pop_front();
        }
        m_sent[sequence] = std::move(record);
        m_sentOrder.push_back(sequence);
        while (m_sentOrder.size() > kSentHistory) {
            m_sent.erase(m_sentOrder.front());
            m_sentOrder.pop_front();
        }
        m_ackOwed = false;
        m_lastSend = now;
        ++m_stats.packetsSent;
        m_stats.reliablePending = m_reliableOut.size();
        return out;
    }

    void Connection::ackPacket(std::uint16_t sequence, double now) {
        const auto it = m_sent.find(sequence);
        if (it == m_sent.end() || it->second.acked) return;
        it->second.acked = true;
        ++m_stats.packetsAcked;
        const float sample = float((now - it->second.time) * 1000.0);
        m_stats.rttMs = m_stats.rttMs == 0.0f ? sample : m_stats.rttMs + (sample - m_stats.rttMs) * 0.1f;
        for (const std::uint16_t id : it->second.reliableIds)
            for (auto o = m_reliableOut.begin(); o != m_reliableOut.end(); ++o)
                if (o->id == id) {
                    m_reliableOut.erase(o);
                    break;
                }
        m_stats.reliablePending = m_reliableOut.size();
    }

    bool Connection::processPacket(const std::uint8_t* data, std::size_t size, double now) {
        if (size < kHeader) return false;
        const std::uint16_t sequence = get16(data);
        const std::uint16_t ack = get16(data + 2);
        const std::uint32_t ackBits = get32(data + 4);
        const int count = data[8];
        // Validate the whole packet before changing any state
        std::size_t offset = kHeader;
        for (int i = 0; i < count; ++i) {
            if (offset + 3 > size) return false;
            const auto channel = Channel(data[offset]);
            const std::size_t length = get16(data + offset + 1);
            offset += 3 + (channel == Channel::Reliable ? 2 : 0);
            if ((channel != Channel::Reliable && channel != Channel::Unreliable) || length > kMaxMessage ||
                offset + length > size)
                return false;
            offset += length;
        }
        if (offset != size) return false;

        // Received bookkeeping (duplicates are ignored for messages but still ack)
        bool duplicate = false;
        if (!m_receivedAny) {
            m_receivedAny = true;
            m_remoteSequence = sequence;
            m_receivedBits = 0;
        } else if (sequenceGreater(sequence, m_remoteSequence)) {
            const std::uint16_t shift = std::uint16_t(sequence - m_remoteSequence);
            m_receivedBits = shift >= 32 ? 0u : (m_receivedBits << shift) | (1u << (shift - 1));
            m_remoteSequence = sequence;
        } else if (sequence == m_remoteSequence) {
            duplicate = true;
        } else {
            const std::uint16_t back = std::uint16_t(m_remoteSequence - sequence);
            if (back > 32) return true; // Too old to track: ignore entirely
            const std::uint32_t bit = 1u << (back - 1);
            duplicate = (m_receivedBits & bit) != 0;
            m_receivedBits |= bit;
        }
        m_ackOwed = true;
        m_lastReceive = now;
        ++m_stats.packetsReceived;

        // Acks for our packets
        ackPacket(ack, now);
        for (int i = 0; i < 32; ++i)
            if (ackBits & (1u << i)) ackPacket(std::uint16_t(ack - 1 - i), now);
        if (!m_sentOrder.empty()) {
            std::size_t considered = 0, lost = 0;
            for (const std::uint16_t s : m_sentOrder) {
                const SentPacket& p = m_sent[s];
                if (now - p.time < std::max(0.1, double(m_stats.rttMs) * 2.0 / 1000.0))
                    continue; // Too recent
                ++considered;
                if (!p.acked) ++lost;
            }
            if (considered > 0) m_stats.packetLoss = float(lost) / float(considered);
        }

        // Messages
        offset = kHeader;
        for (int i = 0; i < count; ++i) {
            const auto channel = Channel(data[offset]);
            const std::size_t length = get16(data + offset + 1);
            offset += 3;
            if (channel == Channel::Reliable) {
                const std::uint16_t id = get16(data + offset);
                offset += 2;
                const bool fresh = id == m_nextExpected || sequenceGreater(id, m_nextExpected);
                if (fresh && std::uint16_t(id - m_nextExpected) < 4096)
                    m_reliableIn.emplace(id,
                                         std::vector<std::uint8_t>(data + offset, data + offset + length));
            } else if (!duplicate) {
                m_delivered.push_back(Message{Channel::Unreliable, {data + offset, data + offset + length}});
            }
            offset += length;
        }
        // Deliver reliable messages in order
        for (auto it = m_reliableIn.find(m_nextExpected); it != m_reliableIn.end();
             it = m_reliableIn.find(m_nextExpected)) {
            m_delivered.push_back(Message{Channel::Reliable, std::move(it->second)});
            m_reliableIn.erase(it);
            ++m_nextExpected;
        }
        return true;
    }

    std::vector<Message> Connection::receive() {
        std::vector<Message> out;
        out.swap(m_delivered);
        return out;
    }

} // namespace mge::net
