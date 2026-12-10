#pragma once

#include <mge/core/Json.h>
#include <mge/net/Session.h>

#include <string>
#include <vector>

// Networking (#223): a lobby before the match. Players connect to the host by address (NetClient::connect),
// join with a name and toggle ready; the host's list is the truth and is sent to everyone on every change;
// when all are ready the host calls start(settings) and every client receives the settings (map, seed,
// rules…). Lobby messages use a tag byte (0x4c) on the reliable channel; other messages are returned
// untouched.
namespace mge::net {

    inline constexpr ClientId kHostPlayer = 0xfffffffeu;

    struct LobbyPlayer {
        ClientId client = kNoClient; // kHostPlayer for the host
        std::string name;
        bool ready = false;
    };

    class LobbyHost {
    public:
        LobbyHost(NetServer& server, std::string hostName);
        // Call after server.update(); returns the events the lobby didn't consume
        std::vector<NetEvent> update();
        void setReady(bool ready);
        const std::vector<LobbyPlayer>& players() const { return m_players; }
        bool allReady() const;
        void start(const json::Value& settings); // Sends the settings to every player
        bool started() const { return m_started; }

    private:
        void broadcastList();

        NetServer& m_server;
        std::vector<LobbyPlayer> m_players;
        bool m_started = false;
    };

    class LobbyClient {
    public:
        LobbyClient(NetClient& client, std::string name);
        // Call after client.update(); returns the events the lobby didn't consume
        std::vector<NetEvent> update();
        void setReady(bool ready);
        const std::vector<LobbyPlayer>& players() const { return m_players; }
        bool started() const { return m_started; }
        const json::Value& settings() const { return m_settings; }

    private:
        NetClient& m_client;
        std::string m_name;
        bool m_ready = false;
        std::vector<LobbyPlayer> m_players;
        bool m_started = false;
        json::Value m_settings;
    };

} // namespace mge::net
