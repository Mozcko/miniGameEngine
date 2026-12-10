#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>

// Networking (#223), layer 2: one reliable/unreliable message stream over unreliable datagrams (the design of
// Glenn Fiedler's "Reliable UDP" articles). Every packet carries a sequence number, the latest received
// sequence and a 32-bit ack field; reliable messages are resent until a packet that carried them is acked and
// are delivered once, in order. Unreliable messages are sent once. RTT is estimated from acks. A Connection
// only builds and parses payloads – NetServer / NetClient put them in datagrams and run the handshake.
namespace mge::net {

    enum class Channel : std::uint8_t {
        Unreliable = 0, // May be lost or arrive out of order (state snapshots)
        Reliable = 1    // Delivered exactly once, in order (events, chat, RPCs)
    };

    struct Message {
        Channel channel = Channel::Reliable;
        std::vector<std::uint8_t> data;
    };

    struct ConnectionStats {
        float rttMs = 0.0f;      // Smoothed round-trip time
        float packetLoss = 0.0f; // Fraction of recent packets not acked
        std::uint64_t packetsSent = 0, packetsReceived = 0, packetsAcked = 0;
        std::uint64_t messagesResent = 0;
        std::size_t reliablePending = 0; // Sent, not yet acked
    };

    class Connection {
    public:
        static constexpr std::size_t kMaxMessage = 1024; // Bytes per message
        static constexpr std::size_t kMaxReliablePending =
            1024; // Unacked reliable messages before send() fails

        // false: the message is too large, or too many reliable messages are unacked (the link is down)
        bool send(Channel channel, const std::uint8_t* data, std::size_t size);
        bool send(Channel channel, const std::vector<std::uint8_t>& data) {
            return send(channel, data.data(), data.size());
        }

        // The payload of the next packet (header + as many messages as fit in `budget` bytes), or empty when
        // there is nothing to send and no ack is owed. keepAlive forces an (acks-only) packet.
        std::vector<std::uint8_t> buildPacket(double now, std::size_t budget, bool keepAlive = false);
        // Parses a payload from buildPacket; returns false if malformed. Delivered messages go to receive().
        bool processPacket(const std::uint8_t* data, std::size_t size, double now);
        // Delivered messages, in order for the reliable channel
        std::vector<Message> receive();

        const ConnectionStats& stats() const { return m_stats; }
        double lastReceiveTime() const { return m_lastReceive; }
        double lastSendTime() const { return m_lastSend; }

    private:
        struct Outgoing {
            std::uint16_t id;
            std::vector<std::uint8_t> data;
            double lastSent = -1.0;
        };
        struct SentPacket {
            double time;
            std::vector<std::uint16_t> reliableIds;
            bool acked = false;
        };

        void ackPacket(std::uint16_t sequence, double now);
        double resendDelay() const;

        std::uint16_t m_nextSequence = 0;
        std::uint16_t m_remoteSequence = 0;
        std::uint32_t m_receivedBits = 0; // Bit i = remoteSequence − 1 − i received
        bool m_receivedAny = false;
        bool m_ackOwed = false;
        std::map<std::uint16_t, SentPacket> m_sent; // Recent packets by sequence (bounded)
        std::deque<std::uint16_t> m_sentOrder;

        std::uint16_t m_nextReliableId = 0;
        std::deque<Outgoing> m_reliableOut;
        std::deque<std::vector<std::uint8_t>> m_unreliableOut;

        std::uint16_t m_nextExpected = 0;                                // Next reliable id to deliver
        std::map<std::uint16_t, std::vector<std::uint8_t>> m_reliableIn; // Out-of-order buffer
        std::vector<Message> m_delivered;

        ConnectionStats m_stats;
        double m_lastReceive = 0.0;
        double m_lastSend = -1.0;
    };

    // Wrapping 16-bit sequence comparison: a is newer than b
    inline bool sequenceGreater(std::uint16_t a, std::uint16_t b) {
        return ((a > b) && (a - b <= 32768)) || ((a < b) && (b - a > 32768));
    }

} // namespace mge::net
