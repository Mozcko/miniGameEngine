#include <mge/net/Lobby.h>

#include <mge/core/serial/SaveFile.h>

#include <algorithm>

namespace mge::net {

    namespace {
        constexpr std::uint8_t kLobbyTag = 0x4c;

        std::vector<std::uint8_t> lobbyMessage(const json::Value& value) {
            std::vector<std::uint8_t> out{kLobbyTag};
            const std::vector<std::uint8_t> body = encodeBinary(value);
            out.insert(out.end(), body.begin(), body.end());
            return out;
        }

        std::optional<json::Value> parseLobby(const NetEvent& e) {
            if (e.type != NetEventType::Message || e.message.data.empty() || e.message.data[0] != kLobbyTag)
                return std::nullopt;
            return decodeBinary(e.message.data.data() + 1, e.message.data.size() - 1);
        }
    } // namespace

    LobbyHost::LobbyHost(NetServer& server, std::string hostName) : m_server(server) {
        m_players.push_back(LobbyPlayer{kHostPlayer, std::move(hostName), false});
    }

    std::vector<NetEvent> LobbyHost::update() {
        std::vector<NetEvent> unhandled;
        bool changed = false;
        for (NetEvent& e : m_server.events()) {
            if (e.type == NetEventType::Disconnected) {
                const auto before = m_players.size();
                m_players.erase(std::remove_if(m_players.begin(), m_players.end(),
                                               [&](const LobbyPlayer& p) { return p.client == e.client; }),
                                m_players.end());
                changed |= m_players.size() != before;
            }
            if (const std::optional<json::Value> message = parseLobby(e)) {
                const std::string kind = message->string("k");
                auto player = std::find_if(m_players.begin(), m_players.end(),
                                           [&](const LobbyPlayer& p) { return p.client == e.client; });
                if (kind == "join" && player == m_players.end() && !m_started) {
                    m_players.push_back(LobbyPlayer{e.client, message->string("name").substr(0, 32), false});
                    changed = true;
                } else if (kind == "ready" && player != m_players.end()) {
                    player->ready = message->boolean("ready");
                    changed = true;
                }
                continue;
            }
            unhandled.push_back(std::move(e));
        }
        if (changed) broadcastList();
        return unhandled;
    }

    void LobbyHost::setReady(bool ready) {
        m_players.front().ready = ready;
        broadcastList();
    }

    bool LobbyHost::allReady() const {
        return std::all_of(m_players.begin(), m_players.end(), [](const LobbyPlayer& p) { return p.ready; });
    }

    void LobbyHost::broadcastList() {
        json::Value message;
        message.object()["k"] = "list";
        json::Value::Array& list = message.object()["players"].array();
        for (const LobbyPlayer& p : m_players) {
            json::Value entry;
            entry.object()["id"] = double(p.client);
            entry.object()["name"] = p.name;
            entry.object()["ready"] = p.ready;
            list.push_back(std::move(entry));
        }
        m_server.broadcast(Channel::Reliable, lobbyMessage(message));
    }

    void LobbyHost::start(const json::Value& settings) {
        json::Value message;
        message.object()["k"] = "start";
        message.object()["settings"] = settings;
        m_server.broadcast(Channel::Reliable, lobbyMessage(message));
        m_started = true;
    }

    LobbyClient::LobbyClient(NetClient& client, std::string name)
        : m_client(client), m_name(std::move(name)) {}

    std::vector<NetEvent> LobbyClient::update() {
        std::vector<NetEvent> unhandled;
        for (NetEvent& e : m_client.events()) {
            if (e.type == NetEventType::Connected) {
                json::Value join;
                join.object()["k"] = "join";
                join.object()["name"] = m_name;
                m_client.send(Channel::Reliable, lobbyMessage(join));
            }
            if (const std::optional<json::Value> message = parseLobby(e)) {
                const std::string kind = message->string("k");
                if (kind == "list") {
                    m_players.clear();
                    for (const json::Value& entry : (*message)["players"].asArray())
                        m_players.push_back(LobbyPlayer{ClientId(entry.number("id")), entry.string("name"),
                                                        entry.boolean("ready")});
                } else if (kind == "start") {
                    m_started = true;
                    m_settings = (*message)["settings"];
                }
                continue;
            }
            unhandled.push_back(std::move(e));
        }
        return unhandled;
    }

    void LobbyClient::setReady(bool ready) {
        m_ready = ready;
        json::Value message;
        message.object()["k"] = "ready";
        message.object()["ready"] = ready;
        m_client.send(Channel::Reliable, lobbyMessage(message));
    }

} // namespace mge::net
