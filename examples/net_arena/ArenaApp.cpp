// net_arena (#376): a dedicated server and bot clients, headless.
//   NET_ARENA=local (default)  server + 2 bots in-process over NetSimulator (100 ms latency, 1 % loss); exits
//                              with 1 if no hit was confirmed by the end (the CI smoke test runs 20 s)
//   NET_ARENA=server           dedicated UDP server on NET_ARENA_PORT (default 27960)
//   NET_ARENA=bot              UDP bot connecting to NET_ARENA_HOST (default 127.0.0.1:27960)
#include "Arena.h"

#include <mge/core/Application.h>
#include <mge/core/Log.h>
#include <mge/core/Clock.h>
#include <mge/net/NetSimulator.h>

#include <cstdlib>
#include <memory>
#include <string>

namespace {
    std::string env(const char* name, const char* fallback) {
        const char* value = std::getenv(name);
        return value && *value ? value : fallback;
    }

    class ArenaApp : public mge::Application {
    public:
        ArenaApp() : mge::Application(config()) {
            // Simulated time: the same run on every machine, as fast as the CPU allows
            if (env("NET_ARENA", "local") == "local")
                setClock(std::make_unique<mge::ManualClock>(1.0 / 60.0));
        }

    protected:
        bool onInit() override {
            m_mode = env("NET_ARENA", "local");
            mge::net::ReplicationConfig replication;
            replication.compactTransforms = true;
            const auto port = std::uint16_t(std::stoi(env("NET_ARENA_PORT", "27960")));
            if (m_mode == "local") {
                m_simulator = std::make_unique<mge::net::NetSimulator>(376);
                m_simulator->setConditions({100.0f, 10.0f, 0.01f, 0.0f});
                m_serverTransport = m_simulator->createEndpoint(4000);
                m_server = std::make_unique<arena::Server>(*m_serverTransport, replication);
                for (std::uint16_t i = 0; i < 2; ++i) {
                    m_botTransports.push_back(m_simulator->createEndpoint(std::uint16_t(5000 + i)));
                    m_bots.push_back(std::make_unique<arena::Bot>(
                        *m_botTransports.back(), mge::net::Address::loopback(4000), i + 1u, replication));
                }
            } else if (m_mode == "server") {
                m_serverTransport = mge::net::UdpTransport::open(port);
                if (!m_serverTransport) return false;
                m_server = std::make_unique<arena::Server>(*m_serverTransport, replication);
                MGE_LOG_INFO("Arena", "dedicated server on port ", port);
            } else if (m_mode == "bot") {
                const auto address = mge::net::Address::parse(env("NET_ARENA_HOST", "127.0.0.1:27960"));
                m_botTransports.push_back(mge::net::UdpTransport::open());
                if (!address || !m_botTransports.back()) {
                    MGE_LOG_ERROR("Arena", "cannot reach the server (NET_ARENA_HOST=host:port)");
                    return false;
                }
                m_bots.push_back(std::make_unique<arena::Bot>(*m_botTransports.back(), *address,
                                                              std::uint32_t(std::rand()), replication));
            } else {
                MGE_LOG_ERROR("Arena", "unknown NET_ARENA mode '", m_mode, "' (local, server or bot)");
                return false;
            }
            return true;
        }

        void onFixedUpdate(float dt) override {
            if (m_simulator) m_simulator->advance(dt);
            m_now += dt;
            const double now = m_simulator ? m_simulator->now() : m_now;
            if (m_server) m_server->update(now, dt);
            for (auto& bot : m_bots) bot->update(now, dt);
            if (++m_ticks % 600 == 0) report();
        }

        void onShutdown() override {
            report();
            if (m_mode != "local") return;
            std::size_t confirmed = 0;
            for (const auto& bot : m_bots) confirmed += bot->confirmedHits();
            if (confirmed == 0 && m_ticks >= 600) {
                MGE_LOG_ERROR("Arena", "no hit was confirmed");
                setExitCode(1);
            }
        }

    private:
        static mge::ApplicationConfig config() {
            mge::ApplicationConfig c;
            c.title = "net_arena";
            c.tickRate = 60.0;
            return c;
        }

        void report() const {
            if (m_server)
                MGE_LOG_INFO("Arena", "server: ", m_server->players(), " players, ", m_server->hits(),
                             " hits of ", m_server->shots(), " shots");
            for (std::size_t i = 0; i < m_bots.size(); ++i)
                MGE_LOG_INFO("Arena", "bot ", i, ": ", m_bots[i]->confirmedHits(), " confirmed hits, ",
                             m_bots[i]->localHits(), " seen hitting, ", m_bots[i]->shots(), " shots");
        }

        std::string m_mode;
        std::unique_ptr<mge::net::NetSimulator> m_simulator;
        std::unique_ptr<mge::net::Transport> m_serverTransport;
        std::vector<std::unique_ptr<mge::net::Transport>> m_botTransports;
        std::unique_ptr<arena::Server> m_server;
        std::vector<std::unique_ptr<arena::Bot>> m_bots;
        double m_now = 0.0;
        std::uint64_t m_ticks = 0;
    };
} // namespace

mge::Application* mge::createApplication() {
    return new ArenaApp();
}
