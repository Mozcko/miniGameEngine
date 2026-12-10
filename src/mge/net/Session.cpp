#include <mge/net/Session.h>

#include <mge/core/Log.h>
#include <mge/core/Random.h>

#include <algorithm>

namespace mge::net {

    namespace {
        // Packet types
        constexpr std::uint8_t kConnect = 1, kAccept = 2, kReject = 3, kData = 4, kDisconnect = 5;
        constexpr std::size_t kFrame = 4 + 1 + 4;   // protocol, type, key
        constexpr std::size_t kConnectPadding = 64; // CONNECT is at least as large as any reply
        constexpr int kMaxPacketsPerTick = 8;

        void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
        }
        std::uint32_t get32(const std::uint8_t* p) {
            return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
                   (std::uint32_t(p[3]) << 24);
        }

        std::vector<std::uint8_t> frame(std::uint32_t protocol, std::uint8_t type, std::uint32_t key,
                                        const std::vector<std::uint8_t>& body) {
            std::vector<std::uint8_t> out;
            out.reserve(kFrame + body.size());
            put32(out, protocol);
            out.push_back(type);
            put32(out, key);
            out.insert(out.end(), body.begin(), body.end());
            return out;
        }

        std::uint32_t nextRandom(std::uint64_t& state) {
            state = splitmix64(state);
            return std::uint32_t(state >> 32) | 1u; // Never 0
        }
    } // namespace

    // ---- Server ----

    NetServer::NetServer(Transport& transport, const SessionConfig& config)
        : m_transport(transport), m_config(config),
          m_rng(config.seed ? config.seed
                            : (std::uint64_t(transport.localAddress().port) << 32) ^ config.protocolId) {}

    void NetServer::sendRaw(const Address& to, std::uint8_t type, std::uint32_t key,
                            const std::vector<std::uint8_t>& body) {
        const std::vector<std::uint8_t> packet = frame(m_config.protocolId, type, key, body);
        m_transport.send(to, packet.data(), packet.size());
    }

    void NetServer::update(double now) {
        while (std::optional<Datagram> d = m_transport.receive()) {
            const std::vector<std::uint8_t>& p = d->data;
            if (p.size() < kFrame || get32(p.data()) != m_config.protocolId) continue;
            const std::uint8_t type = p[4];
            const std::uint32_t key = get32(p.data() + 5);
            auto client = std::find_if(m_clients.begin(), m_clients.end(),
                                       [&](const auto& c) { return c.second.address == d->from; });
            if (type == kConnect) {
                if (p.size() < kFrame + kConnectPadding) continue; // Unpadded: ignore (no amplification)
                const std::uint32_t nonce = get32(p.data() + kFrame);
                if (client != m_clients.end()) {
                    // Repeated CONNECT: answer again (the ACCEPT may have been lost)
                    std::vector<std::uint8_t> body;
                    put32(body, client->first);
                    sendRaw(d->from, kAccept, client->second.key, body);
                    continue;
                }
                if (m_clients.size() >= m_config.maxClients) {
                    sendRaw(d->from, kReject, 0, {std::uint8_t(DisconnectReason::ServerFull)});
                    continue;
                }
                const ClientId id = m_nextId++;
                Client& c = m_clients[id];
                c.address = d->from;
                c.connectedAt = now;
                c.key = nonce ^ nextRandom(m_rng);
                if (c.key == 0) c.key = 1;
                std::vector<std::uint8_t> body;
                put32(body, id);
                sendRaw(d->from, kAccept, c.key, body);
                m_events.push_back(NetEvent{NetEventType::Connected, id, DisconnectReason::None, {}});
                continue;
            }
            if (client == m_clients.end() || key != client->second.key) continue; // Not a session we know
            if (type == kData) {
                client->second.connection.processPacket(p.data() + kFrame, p.size() - kFrame, now);
                for (Message& m : client->second.connection.receive())
                    m_events.push_back(
                        NetEvent{NetEventType::Message, client->first, DisconnectReason::None, std::move(m)});
            } else if (type == kDisconnect) {
                m_events.push_back(
                    NetEvent{NetEventType::Disconnected, client->first, DisconnectReason::Requested, {}});
                m_clients.erase(client);
            }
        }
        // Timeouts (a new client counts from its CONNECT)
        for (auto it = m_clients.begin(); it != m_clients.end();) {
            const Connection& c = it->second.connection;
            const double last = c.stats().packetsReceived ? c.lastReceiveTime() : it->second.connectedAt;
            if (now - last > m_config.timeout) {
                m_events.push_back(
                    NetEvent{NetEventType::Disconnected, it->first, DisconnectReason::TimedOut, {}});
                it = m_clients.erase(it);
            } else {
                ++it;
            }
        }
        flush(now);
    }

    void NetServer::flush(double now) {
        for (auto& [id, client] : m_clients) {
            for (int i = 0; i < kMaxPacketsPerTick; ++i) {
                const bool keepAlive =
                    i == 0 && now - client.connection.lastSendTime() >= m_config.keepAliveInterval;
                std::vector<std::uint8_t> payload =
                    client.connection.buildPacket(now, Transport::kMaxDatagram - kFrame, keepAlive);
                if (payload.empty()) break;
                sendRaw(client.address, kData, client.key, payload);
            }
            (void)id;
        }
    }

    std::vector<NetEvent> NetServer::events() {
        std::vector<NetEvent> out;
        out.swap(m_events);
        return out;
    }

    bool NetServer::send(ClientId client, Channel channel, const std::vector<std::uint8_t>& data) {
        const auto it = m_clients.find(client);
        return it != m_clients.end() && it->second.connection.send(channel, data);
    }

    void NetServer::broadcast(Channel channel, const std::vector<std::uint8_t>& data) {
        for (auto& entry : m_clients) entry.second.connection.send(channel, data);
    }

    void NetServer::disconnect(ClientId client) {
        const auto it = m_clients.find(client);
        if (it == m_clients.end()) return;
        for (int i = 0; i < 3; ++i) sendRaw(it->second.address, kDisconnect, it->second.key, {});
        m_events.push_back(NetEvent{NetEventType::Disconnected, client, DisconnectReason::Kicked, {}});
        m_clients.erase(it);
    }

    std::vector<ClientId> NetServer::clients() const {
        std::vector<ClientId> ids;
        for (const auto& entry : m_clients) ids.push_back(entry.first);
        return ids;
    }

    const ConnectionStats* NetServer::stats(ClientId client) const {
        const auto it = m_clients.find(client);
        return it == m_clients.end() ? nullptr : &it->second.connection.stats();
    }

    Address NetServer::address(ClientId client) const {
        const auto it = m_clients.find(client);
        return it == m_clients.end() ? Address{} : it->second.address;
    }

    // ---- Client ----

    NetClient::NetClient(Transport& transport, const SessionConfig& config)
        : m_transport(transport), m_config(config) {}

    void NetClient::sendRaw(std::uint8_t type, const std::vector<std::uint8_t>& body) {
        const std::vector<std::uint8_t> packet = frame(m_config.protocolId, type, m_key, body);
        m_transport.send(m_server, packet.data(), packet.size());
    }

    void NetClient::connect(const Address& server, double now) {
        std::uint64_t seed = m_config.seed ? m_config.seed
                                           : (std::uint64_t(m_transport.localAddress().port) << 32) ^
                                                 (std::uint64_t(server.port) << 8) ^ m_config.protocolId;
        m_server = server;
        m_nonce = nextRandom(seed);
        m_key = 0;
        m_id = kNoClient;
        m_connection = Connection();
        m_state = State::Connecting;
        m_connectStart = now;
        m_lastConnectSent = -1.0;
    }

    void NetClient::disconnect() {
        if (m_state == State::Disconnected) return;
        if (m_state == State::Connected)
            for (int i = 0; i < 3; ++i) sendRaw(kDisconnect, {});
        m_state = State::Disconnected;
        m_events.push_back(NetEvent{NetEventType::Disconnected, m_id, DisconnectReason::Requested, {}});
    }

    void NetClient::update(double now) {
        while (std::optional<Datagram> d = m_transport.receive()) {
            const std::vector<std::uint8_t>& p = d->data;
            if (d->from != m_server || p.size() < kFrame || get32(p.data()) != m_config.protocolId) continue;
            const std::uint8_t type = p[4];
            const std::uint32_t key = get32(p.data() + 5);
            if (m_state == State::Connecting) {
                if (type == kAccept && p.size() >= kFrame + 4) {
                    m_key = key;
                    m_id = get32(p.data() + kFrame);
                    m_state = State::Connected;
                    m_connection = Connection();
                    m_connectStart = now; // The silence timeout counts from here until the first packet
                    m_events.push_back(NetEvent{NetEventType::Connected, m_id, DisconnectReason::None, {}});
                } else if (type == kReject) {
                    m_state = State::Disconnected;
                    const auto reason =
                        p.size() > kFrame ? DisconnectReason(p[kFrame]) : DisconnectReason::Rejected;
                    m_events.push_back(NetEvent{NetEventType::Disconnected, m_id, reason, {}});
                }
                continue;
            }
            if (m_state != State::Connected || key != m_key) continue;
            if (type == kData) {
                m_connection.processPacket(p.data() + kFrame, p.size() - kFrame, now);
                for (Message& m : m_connection.receive())
                    m_events.push_back(
                        NetEvent{NetEventType::Message, m_id, DisconnectReason::None, std::move(m)});
            } else if (type == kDisconnect) {
                m_state = State::Disconnected;
                m_events.push_back(NetEvent{NetEventType::Disconnected, m_id, DisconnectReason::Kicked, {}});
            }
        }

        if (m_state == State::Connecting) {
            if (now - m_connectStart > m_config.timeout) {
                m_state = State::Disconnected;
                m_events.push_back(
                    NetEvent{NetEventType::Disconnected, m_id, DisconnectReason::TimedOut, {}});
            } else if (m_lastConnectSent < 0.0 || now - m_lastConnectSent >= 0.1) {
                std::vector<std::uint8_t> body;
                put32(body, m_nonce);
                body.resize(kConnectPadding, 0);
                sendRaw(kConnect, body);
                m_lastConnectSent = now;
            }
            return;
        }
        if (m_state != State::Connected) return;
        const double last =
            m_connection.stats().packetsReceived ? m_connection.lastReceiveTime() : m_connectStart;
        if (now - last > m_config.timeout) {
            m_state = State::Disconnected;
            m_events.push_back(NetEvent{NetEventType::Disconnected, m_id, DisconnectReason::TimedOut, {}});
            return;
        }
        for (int i = 0; i < kMaxPacketsPerTick; ++i) {
            const bool keepAlive = i == 0 && now - m_connection.lastSendTime() >= m_config.keepAliveInterval;
            std::vector<std::uint8_t> payload =
                m_connection.buildPacket(now, Transport::kMaxDatagram - kFrame, keepAlive);
            if (payload.empty()) break;
            sendRaw(kData, payload);
        }
    }

    std::vector<NetEvent> NetClient::events() {
        std::vector<NetEvent> out;
        out.swap(m_events);
        return out;
    }

    bool NetClient::send(Channel channel, const std::vector<std::uint8_t>& data) {
        return m_state == State::Connected && m_connection.send(channel, data);
    }

} // namespace mge::net
