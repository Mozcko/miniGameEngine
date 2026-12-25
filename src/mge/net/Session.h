#pragma once

#include <mge/net/Connection.h>
#include <mge/net/Transport.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Networking (#223), layer 3: sessions. NetServer accepts up to maxClients connections on a Transport (a
// listen server is just a NetServer plus a local player); NetClient connects to one server. Both are polled:
// call update(now) once per tick with the game clock (or NetSimulator::now()), then read events().
//
// Handshake: the client repeats a padded CONNECT (protocol id, client nonce) every 0.1 s; the server answers
// ACCEPT (client id, session key = nonce ^ server salt) or REJECT (full); packets of another protocol id are
// ignored. Every later packet carries the session key, so stray or spoofed datagrams are ignored. Silence
// longer than `timeout` ends the session; disconnect() sends DISCONNECT three times.
namespace mge::net {

    using ClientId = std::uint32_t;
    inline constexpr ClientId kNoClient = 0xffffffffu;

    enum class NetEventType : std::uint8_t {
        Connected,
        Disconnected,
        Message
    };
    enum class DisconnectReason : std::uint8_t {
        None,
        Requested,
        TimedOut,
        Rejected,
        ServerFull,
        Kicked
    };

    struct NetEvent {
        NetEventType type = NetEventType::Message;
        ClientId client = kNoClient; // Server events; the client's own id on a NetClient
        DisconnectReason reason = DisconnectReason::None;
        Message message;
    };

    struct SessionConfig {
        std::uint32_t protocolId = 0x4d474531u; // Both sides must match ("MGE1"); use your game's
        double timeout = 5.0;                   // Seconds of silence before a disconnect
        double keepAliveInterval = 0.1;         // Send an (acks-only) packet at least this often
        std::size_t maxClients = 16;            // Server only
        std::uint64_t seed = 0;                 // Salt / nonce source (0 = from the address and protocol)
    };

    class NetServer {
    public:
        NetServer(Transport& transport, const SessionConfig& config = {});
        void update(double now);
        std::vector<NetEvent> events(); // Since the last call

        bool send(ClientId client, Channel channel, const std::vector<std::uint8_t>& data);
        void broadcast(Channel channel, const std::vector<std::uint8_t>& data);
        void disconnect(ClientId client); // Kick
        std::vector<ClientId> clients() const;
        std::size_t clientCount() const { return m_clients.size(); }
        const ConnectionStats* stats(ClientId client) const;
        Address address(ClientId client) const;

    private:
        struct Client {
            Address address;
            std::uint32_t key = 0;
            double connectedAt = 0.0;
            Connection connection;
        };
        void sendRaw(const Address& to, std::uint8_t type, std::uint32_t key,
                     const std::vector<std::uint8_t>& body);
        void flush(double now);

        Transport& m_transport;
        SessionConfig m_config;
        std::uint64_t m_rng;
        ClientId m_nextId = 0;
        std::map<ClientId, Client> m_clients;
        std::vector<NetEvent> m_events;
    };

    class NetClient {
    public:
        enum class State : std::uint8_t {
            Disconnected,
            Connecting,
            Connected
        };

        NetClient(Transport& transport, const SessionConfig& config = {});
        void connect(const Address& server, double now);
        void disconnect();
        void update(double now);
        std::vector<NetEvent> events();

        bool send(Channel channel, const std::vector<std::uint8_t>& data);
        State state() const { return m_state; }
        ClientId id() const { return m_id; }
        const ConnectionStats& stats() const { return m_connection.stats(); }

    private:
        void sendRaw(std::uint8_t type, const std::vector<std::uint8_t>& body);

        Transport& m_transport;
        SessionConfig m_config;
        State m_state = State::Disconnected;
        Address m_server;
        std::uint32_t m_nonce = 0;
        std::uint32_t m_key = 0;
        ClientId m_id = kNoClient;
        double m_connectStart = 0.0, m_lastConnectSent = -1.0;
        Connection m_connection;
        std::vector<NetEvent> m_events;
    };

} // namespace mge::net
