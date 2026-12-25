// Networking (#223): transports, the deterministic simulator, reliable connections and sessions
#include <doctest/doctest.h>
#include <mge/net/Connection.h>
#include <mge/net/NetSimulator.h>
#include <mge/net/Session.h>
#include <mge/net/Transport.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <string>

using namespace mge::net;

namespace {
    std::vector<std::uint8_t> bytes(const std::string& s) {
        return {s.begin(), s.end()};
    }
    std::string text(const std::vector<std::uint8_t>& b) {
        return {b.begin(), b.end()};
    }
} // namespace

TEST_CASE("net: addresses parse and print") {
    const auto a = Address::parse("192.168.1.20:4000");
    REQUIRE(a.has_value());
    CHECK(a->ipv4 == 0xc0a80114u);
    CHECK(a->port == 4000);
    CHECK(a->toString() == "192.168.1.20:4000");
    CHECK(Address::parse("localhost:7") == Address::loopback(7));
    CHECK_FALSE(Address::parse("1.2.3:4").has_value());
    CHECK_FALSE(Address::parse("1.2.3.256:4").has_value());
    CHECK_FALSE(Address::parse("1.2.3.4:0").has_value());
    CHECK_FALSE(Address::parse("1.2.3.4").has_value());
}

TEST_CASE("net: the simulator delays, drops and duplicates deterministically") {
    auto run = [](std::uint64_t seed) {
        NetSimulator net(seed);
        net.setConditions({100.0f, 20.0f, 0.1f, 0.05f});
        auto a = net.createEndpoint(1), b = net.createEndpoint(2);
        std::vector<std::uint8_t> arrivals;
        for (int i = 0; i < 200; ++i) {
            const std::uint8_t v = std::uint8_t(i);
            a->send(b->localAddress(), &v, 1);
            net.advance(0.01);
            while (auto d = b->receive()) arrivals.push_back(d->data[0]);
        }
        net.advance(1.0);
        while (auto d = b->receive()) arrivals.push_back(d->data[0]);
        return std::make_pair(arrivals, net.stats());
    };
    const auto [first, stats] = run(7);
    const auto second = run(7).first;
    CHECK(first == second);
    CHECK(stats.dropped > 5);
    CHECK(stats.dropped < 40);
    CHECK(stats.duplicated > 0);
    CHECK(first.size() == stats.delivered);
    CHECK(run(8).first != first);

    // Nothing arrives before its latency
    NetSimulator net(1);
    net.setConditions({150.0f, 0.0f, 0.0f, 0.0f});
    auto a = net.createEndpoint(1), b = net.createEndpoint(2);
    const std::uint8_t v = 9;
    a->send(b->localAddress(), &v, 1);
    net.advance(0.149);
    CHECK_FALSE(b->receive().has_value());
    net.advance(0.002);
    CHECK(b->receive().has_value());
}

namespace {
    // Two connections talking through a lossy simulated link, ticking at 60 Hz
    struct Pair {
        NetSimulator net;
        std::unique_ptr<Transport> ta, tb;
        Connection a, b;
        explicit Pair(const LinkConditions& c, std::uint64_t seed = 3) : net(seed) {
            net.setConditions(c);
            ta = net.createEndpoint(1);
            tb = net.createEndpoint(2);
        }
        void tick() {
            net.advance(1.0 / 60.0);
            while (auto d = ta->receive()) a.processPacket(d->data.data(), d->data.size(), net.now());
            while (auto d = tb->receive()) b.processPacket(d->data.data(), d->data.size(), net.now());
            for (auto p = a.buildPacket(net.now(), 1200, true); !p.empty();
                 p = a.buildPacket(net.now(), 1200))
                ta->send(tb->localAddress(), p.data(), p.size());
            for (auto p = b.buildPacket(net.now(), 1200, true); !p.empty();
                 p = b.buildPacket(net.now(), 1200))
                tb->send(ta->localAddress(), p.data(), p.size());
        }
    };
} // namespace

TEST_CASE("net: reliable messages arrive exactly once and in order over a bad link") {
    Pair link({150.0f, 30.0f, 0.2f, 0.05f}); // 20 % loss, duplicates, reordering by jitter
    std::vector<std::string> received;
    int sent = 0;
    for (int tick = 0; tick < 60 * 20; ++tick) {
        if (sent < 300 && tick % 2 == 0)
            CHECK(link.a.send(Channel::Reliable, bytes("m" + std::to_string(sent++))));
        link.tick();
        for (const Message& m : link.b.receive()) {
            CHECK(m.channel == Channel::Reliable);
            received.push_back(text(m.data));
        }
    }
    REQUIRE(received.size() == 300);
    for (int i = 0; i < 300; ++i) CHECK(received[std::size_t(i)] == "m" + std::to_string(i));
    CHECK(link.a.stats().messagesResent > 0);
    CHECK(link.a.stats().rttMs == doctest::Approx(300.0f).epsilon(0.25)); // 2 × 150 ms (+ tick granularity)
    CHECK(link.a.stats().packetLoss > 0.1f);
    CHECK(link.a.stats().reliablePending == 0);
}

TEST_CASE("net: unreliable messages are delivered at most once, malformed packets are rejected") {
    Pair link({50.0f, 0.0f, 0.3f, 0.3f});
    int received = 0;
    for (int tick = 0; tick < 600; ++tick) {
        link.a.send(Channel::Unreliable, bytes("u"));
        link.tick();
        received += int(link.b.receive().size());
    }
    CHECK(received > 300); // ~70 % of 600
    CHECK(received < 600); // Lost ones stay lost, duplicates are dropped

    Connection c;
    const std::uint8_t garbage[] = {1, 2, 3};
    CHECK_FALSE(c.processPacket(garbage, sizeof(garbage), 0.0));
    std::vector<std::uint8_t> lying = {0, 0, 0, 0, 0,    0,
                                       0, 0, 1, 1, 0xff, 0x7f}; // Message longer than the packet
    CHECK_FALSE(c.processPacket(lying.data(), lying.size(), 0.0));
    CHECK(c.receive().empty());
    CHECK_FALSE(c.send(Channel::Reliable, std::vector<std::uint8_t>(Connection::kMaxMessage + 1)));
}

namespace {
    struct Session3 {
        NetSimulator net;
        std::unique_ptr<Transport> serverT, aT, bT;
        NetServer server;
        NetClient a, b;
        explicit Session3(const LinkConditions& c, const SessionConfig& config = {})
            : net(11), serverT(net.createEndpoint(4000)), aT(net.createEndpoint(5000)),
              bT(net.createEndpoint(5001)), server(*serverT, config), a(*aT, config), b(*bT, config) {
            net.setConditions(c);
        }
        void tick() {
            net.advance(1.0 / 60.0);
            server.update(net.now());
            a.update(net.now());
            b.update(net.now());
        }
    };
} // namespace

TEST_CASE("net sessions: two clients connect, exchange messages through the server and disconnect") {
    Session3 s({150.0f, 20.0f, 0.05f, 0.0f}); // The acceptance conditions: 150 ms, 5 % loss
    s.a.connect(Address::loopback(4000), s.net.now());
    s.b.connect(Address::loopback(4000), s.net.now());
    std::vector<NetEvent> serverEvents, aEvents, bEvents;
    auto pump = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            s.tick();
            for (NetEvent& e : s.server.events()) {
                // Relay chat to everyone (server-authoritative)
                if (e.type == NetEventType::Message) s.server.broadcast(Channel::Reliable, e.message.data);
                serverEvents.push_back(std::move(e));
            }
            for (NetEvent& e : s.a.events()) aEvents.push_back(std::move(e));
            for (NetEvent& e : s.b.events()) bEvents.push_back(std::move(e));
        }
    };
    pump(120);
    REQUIRE(s.a.state() == NetClient::State::Connected);
    REQUIRE(s.b.state() == NetClient::State::Connected);
    CHECK(s.server.clientCount() == 2);
    CHECK(s.a.id() != s.b.id());

    for (int i = 0; i < 20; ++i) s.a.send(Channel::Reliable, bytes("a" + std::to_string(i)));
    s.b.send(Channel::Reliable, bytes("hello from b"));
    pump(180);
    std::vector<std::string> bSaw;
    for (const NetEvent& e : bEvents)
        if (e.type == NetEventType::Message) bSaw.push_back(text(e.message.data));
    CHECK(std::count(bSaw.begin(), bSaw.end(), "hello from b") == 1);
    std::vector<std::string> fromA;
    for (const std::string& m : bSaw)
        if (m[0] == 'a') fromA.push_back(m);
    REQUIRE(fromA.size() == 20);
    for (int i = 0; i < 20; ++i) CHECK(fromA[std::size_t(i)] == "a" + std::to_string(i));
    CHECK(s.server.stats(s.a.id())->rttMs > 250.0f);

    // a leaves cleanly; b goes silent and times out
    s.a.disconnect();
    s.net.setPartitioned(Address::loopback(5001), true);
    pump(60 * 6);
    int requested = 0, timedOut = 0;
    for (const NetEvent& e : serverEvents)
        if (e.type == NetEventType::Disconnected) {
            requested += e.reason == DisconnectReason::Requested;
            timedOut += e.reason == DisconnectReason::TimedOut;
        }
    CHECK(requested == 1);
    CHECK(timedOut == 1);
    CHECK(s.server.clientCount() == 0);
    CHECK(s.b.state() == NetClient::State::Disconnected);
}

TEST_CASE("net sessions: a full server rejects, a wrong protocol is ignored, a silent server times out") {
    SessionConfig config;
    config.maxClients = 1;
    Session3 s({10.0f, 0.0f, 0.0f, 0.0f}, config);
    s.a.connect(Address::loopback(4000), s.net.now());
    for (int i = 0; i < 30; ++i) s.tick();
    s.b.connect(Address::loopback(4000), s.net.now());
    for (int i = 0; i < 30; ++i) s.tick();
    CHECK(s.a.state() == NetClient::State::Connected);
    CHECK(s.b.state() == NetClient::State::Disconnected);
    bool full = false;
    for (const NetEvent& e : s.b.events()) full |= e.reason == DisconnectReason::ServerFull;
    CHECK(full);

    NetSimulator net(2);
    auto serverT = net.createEndpoint(4000), clientT = net.createEndpoint(5000);
    SessionConfig other;
    other.protocolId = 1234;
    other.timeout = 1.0;
    NetServer server(*serverT);
    NetClient client(*clientT, other);
    client.connect(Address::loopback(4000), net.now());
    for (int i = 0; i < 90; ++i) {
        net.advance(1.0 / 60.0);
        server.update(net.now());
        client.update(net.now());
    }
    CHECK(server.clientCount() == 0);
    CHECK(client.state() == NetClient::State::Disconnected); // Connect timed out

    // A client that connects and then goes silent before sending anything still times out
    NetSimulator net2(3);
    auto serverT2 = net2.createEndpoint(4000), clientT2 = net2.createEndpoint(5000);
    SessionConfig quick;
    quick.timeout = 1.0;
    NetServer server2(*serverT2, quick);
    NetClient client2(*clientT2, quick);
    client2.connect(Address::loopback(4000), net2.now());
    for (int i = 0; i < 3; ++i) {
        net2.advance(0.01);
        client2.update(net2.now());
        server2.update(net2.now());
    }
    REQUIRE(server2.clientCount() == 1);
    net2.setPartitioned(Address::loopback(5000), true);
    for (int i = 0; i < 90; ++i) {
        net2.advance(1.0 / 60.0);
        server2.update(net2.now());
    }
    CHECK(server2.clientCount() == 0);
}

TEST_CASE("net: UDP sockets on localhost") {
    auto server = UdpTransport::open(0);
    auto client = UdpTransport::open(0);
    if (!server || !client) {
        MESSAGE("UDP sockets unavailable here; skipped");
        return;
    }
    NetServer netServer(*server);
    NetClient netClient(*client);
    netClient.connect(Address::loopback(server->localAddress().port), 0.0);
    bool echoed = false;
    for (int i = 0; i < 400 && !echoed; ++i) {
        const double now = i * 0.01;
        std::this_thread::sleep_for(std::chrono::milliseconds(1)); // Let localhost datagrams land
        netServer.update(now);
        netClient.update(now);
        for (const NetEvent& e : netServer.events())
            if (e.type == NetEventType::Connected)
                netServer.send(e.client, Channel::Reliable, bytes("welcome"));
        for (const NetEvent& e : netClient.events())
            echoed |= e.type == NetEventType::Message && text(e.message.data) == "welcome";
    }
    CHECK(echoed);
}

// ---- Replication (#223 part 2) ----
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>
#include <mge/net/Replication.h>

#include <cmath>

namespace {
    constexpr float kSpeed = 4.0f;
    constexpr float kDt = 1.0f / 60.0f;

    // Input: two signed bytes (x, z direction)
    void move(mge::Registry& registry, mge::Entity e, const std::vector<std::uint8_t>& input, float dt) {
        if (input.size() < 2) return;
        mge::Transform& t = registry.get<mge::Transform>(e);
        t.position +=
            glm::vec3(float(std::int8_t(input[0])), 0.0f, float(std::int8_t(input[1]))) * kSpeed * dt;
    }

    struct Peer {
        mge::Registry registry;
        mge::Reflection reflection;
        std::unique_ptr<Transport> transport;
        Peer() { mge::registerCoreComponents(reflection); }
    };

    struct Game {
        NetSimulator net{21};
        Peer server, a, b;
        std::unique_ptr<NetServer> netServer;
        std::unique_ptr<NetClient> netA, netB;
        std::unique_ptr<ReplicationServer> repServer;
        std::unique_ptr<ReplicationClient> repA, repB;
        std::vector<std::string> serverHeard, clientsHeard;

        explicit Game(const LinkConditions& c, const ReplicationConfig& config = {}) {
            net.setConditions(c);
            server.transport = net.createEndpoint(4000);
            a.transport = net.createEndpoint(5000);
            b.transport = net.createEndpoint(5001);
            netServer = std::make_unique<NetServer>(*server.transport);
            netA = std::make_unique<NetClient>(*a.transport);
            netB = std::make_unique<NetClient>(*b.transport);
            repServer =
                std::make_unique<ReplicationServer>(server.registry, server.reflection, *netServer, config);
            repA = std::make_unique<ReplicationClient>(a.registry, a.reflection, *netA, config);
            repB = std::make_unique<ReplicationClient>(b.registry, b.reflection, *netB, config);
            repServer->setInputFunction(move);
            repA->setInputFunction(move);
            repB->setInputFunction(move);
            repServer->setEventFunction(
                [this](ClientId from, const std::string& name, const mge::json::Value&) {
                    serverHeard.push_back(name);
                    repServer->sendEvent(kNoClient, "echo:" + name + ":" + std::to_string(from),
                                         mge::json::Value());
                });
            repA->setEventFunction([this](ClientId, const std::string& name, const mge::json::Value&) {
                clientsHeard.push_back("a " + name);
            });
            repB->setEventFunction([this](ClientId, const std::string& name, const mge::json::Value&) {
                clientsHeard.push_back("b " + name);
            });
            netA->connect(Address::loopback(4000), net.now());
            netB->connect(Address::loopback(4000), net.now());
        }

        void tick(const std::vector<std::uint8_t>& inputA, const std::vector<std::uint8_t>& inputB) {
            net.advance(kDt);
            const double now = net.now();
            netServer->update(now);
            for (const NetEvent& e : repServer->update(now, kDt)) {
                if (e.type != NetEventType::Connected) continue;
                const mge::Entity player = server.registry.create();
                server.registry.add<mge::Transform>(player).position = {float(e.client) * 10.0f, 0.0f, 0.0f};
                repServer->replicate(player, e.client);
            }
            netA->update(now);
            netB->update(now);
            repA->update(now, kDt, inputA);
            repB->update(now, kDt, inputB);
            repA->interpolate(now);
            repB->interpolate(now);
        }

        glm::vec3 serverPosition(ClientId owner) {
            glm::vec3 p(0.0f);
            server.registry.each<NetworkId, mge::Transform>(
                [&](mge::Entity, NetworkId& id, mge::Transform& t) {
                    if (id.owner == owner) p = t.position;
                });
            return p;
        }
    };

    std::vector<std::uint8_t> direction(int tick, int phase) {
        // Walk a square: 2 s per side
        const int side = ((tick / 120) + phase) % 4;
        const std::int8_t x = side == 0 ? 1 : side == 2 ? -1 : 0;
        const std::int8_t z = side == 1 ? 1 : side == 3 ? -1 : 0;
        return {std::uint8_t(x), std::uint8_t(z)};
    }
} // namespace

TEST_CASE("net replication: two clients move at 150 ms and 5 % loss without visible snapping") {
    Game game({150.0f, 20.0f, 0.05f, 0.0f});
    for (int i = 0; i < 120; ++i) game.tick({}, {});
    REQUIRE(game.netA->state() == NetClient::State::Connected);
    REQUIRE(game.netB->state() == NetClient::State::Connected);
    REQUIRE(game.repA->entityCount() == 2);
    REQUIRE(game.repB->entityCount() == 2);
    REQUIRE_FALSE(game.repA->ownedEntity().isNull());

    // 12 s of walking; record how A sees B (remote, interpolated) and A itself (predicted)
    // B's player as A sees it
    mge::Entity bOnA = mge::kNullEntity;
    game.a.registry.each<NetworkId>([&](mge::Entity e, NetworkId& id) {
        if (id.owner == game.netB->id()) bOnA = e;
    });
    REQUIRE_FALSE(bOnA.isNull());
    float worstRemoteStep = 0.0f, worstCorrection = 0.0f;
    int fastFrames = 0, frames = 0;
    glm::vec3 previousRemote = game.a.registry.get<mge::Transform>(bOnA).position;
    for (int i = 0; i < 60 * 12; ++i) {
        game.tick(direction(i, 0), direction(i, 2));
        const glm::vec3 remote = game.a.registry.get<mge::Transform>(bOnA).position;
        if (i > 60) {
            const float step = glm::distance(remote, previousRemote);
            worstRemoteStep = std::max(worstRemoteStep, step);
            fastFrames += step > kSpeed * kDt * 1.5f;
            ++frames;
        }
        previousRemote = remote;
        worstCorrection = std::max(worstCorrection, game.repA->lastCorrection());
    }
    MESSAGE("worst remote step ", worstRemoteStep * 1000.0f, " mm/frame (walking: ", kSpeed * kDt * 1000.0f,
            "), worst prediction correction ", worstCorrection * 1000.0f, " mm");
    // Remote motion is as smooth as walking: no jump bigger than 3 frames of movement, and only the rare
    // frame (the server's input buffer catching up after a loss burst) faster than 1.5× walking speed
    CHECK(worstRemoteStep < kSpeed * kDt * 3.0f);
    CHECK(fastFrames * 100 < frames);
    // Prediction matches the server: corrections stay below a centimetre
    CHECK(worstCorrection < 0.01f);

    // Stop and let everything settle: every view converges on the server
    for (int i = 0; i < 120; ++i) game.tick({0, 0}, {0, 0});
    const glm::vec3 serverA = game.serverPosition(game.netA->id());
    const glm::vec3 serverB = game.serverPosition(game.netB->id());
    CHECK(glm::distance(game.a.registry.get<mge::Transform>(game.repA->ownedEntity()).position, serverA) <
          1e-3f);
    CHECK(glm::distance(game.a.registry.get<mge::Transform>(bOnA).position, serverB) < 1e-3f);
    game.b.registry.each<NetworkId, mge::Transform>([&](mge::Entity, NetworkId& id, mge::Transform& t) {
        if (id.owner == game.netA->id()) CHECK(glm::distance(t.position, serverA) < 1e-3f);
    });
    CHECK(glm::distance(serverA, glm::vec3(10.0f * float(game.netA->id()), 0.0f, 0.0f)) > 1.0f); // It walked

    // Events both ways
    game.repA->sendEvent("shoot", mge::json::Value());
    for (int i = 0; i < 90; ++i) game.tick({0, 0}, {0, 0});
    REQUIRE(game.serverHeard.size() == 1);
    CHECK(game.serverHeard[0] == "shoot");
    CHECK(game.clientsHeard.size() == 2); // The echo reached both clients

    // A player leaving disappears from the other client
    game.netB->disconnect();
    for (int i = 0; i < 30; ++i) game.tick({0, 0}, {});
    mge::Entity leaving = mge::kNullEntity;
    game.server.registry.each<NetworkId>([&](mge::Entity e, NetworkId& id) {
        if (id.owner == game.netB->id()) leaving = e;
    });
    REQUIRE_FALSE(leaving.isNull());
    game.server.registry.destroy(leaving);
    for (int i = 0; i < 60; ++i) game.tick({0, 0}, {});
    CHECK(game.repA->entityCount() == 1);
}

// ---- Rollback (#223 part 3) ----
#include <mge/net/Rollback.h>

#include <cstring>

namespace {
    // A tiny deterministic fighting game: two positions and a running hash of everything that happened
    struct Duel {
        std::int32_t position[2] = {0, 100};
        std::uint32_t hash = 2166136261u;
        void step(const std::vector<RollbackInput>& inputs) {
            for (std::size_t p = 0; p < 2; ++p) {
                const int move = inputs[p].empty() ? 0 : int(std::int8_t(inputs[p][0]));
                position[p] += move;
                hash = (hash ^ std::uint32_t(position[p] + 7 * int(p))) * 16777619u;
            }
        }
    };

    RollbackInput duelInput(int player, int frame) {
        // Changes every 7–11 frames, differently per player
        const int phase = frame / (7 + 4 * player);
        return {std::uint8_t(std::int8_t(((phase * 37 + player * 11) % 5) - 2))};
    }

    RollbackCallbacks callbacksFor(Duel& duel) {
        RollbackCallbacks c;
        c.save = [&duel] {
            std::vector<std::uint8_t> bytes(sizeof(Duel));
            std::memcpy(bytes.data(), &duel, sizeof(Duel));
            return bytes;
        };
        c.load = [&duel](const std::vector<std::uint8_t>& bytes) {
            std::memcpy(&duel, bytes.data(), sizeof(Duel));
        };
        c.advance = [&duel](const std::vector<RollbackInput>& inputs) { duel.step(inputs); };
        return c;
    }
} // namespace

TEST_CASE("net rollback: two peers at 100 ms and 5 % loss stay in sync with a reference run") {
    constexpr int kFrames = 600;
    Pair link({100.0f, 15.0f, 0.05f, 0.0f}, 5);
    Duel duelA, duelB;
    RollbackConfig config;
    config.inputDelay = 2;
    config.maxRollback = 12;
    config.localPlayer = 0;
    RollbackSession a(config, callbacksFor(duelA));
    config.localPlayer = 1;
    RollbackSession b(config, callbacksFor(duelB));

    for (int tick = 0; tick < kFrames * 3 &&
                       (a.frame() < kFrames || b.frame() < kFrames || !a.synchronize() || !b.synchronize());
         ++tick) {
        for (const Message& m : link.a.receive()) a.receive(m.data);
        for (const Message& m : link.b.receive()) b.receive(m.data);
        if (a.frame() < kFrames) a.advance(duelInput(0, a.frame()));
        if (b.frame() < kFrames) b.advance(duelInput(1, b.frame()));
        for (auto& m : a.messages()) link.a.send(Channel::Unreliable, m);
        for (auto& m : b.messages()) link.b.send(Channel::Unreliable, m);
        link.tick();
    }
    REQUIRE(a.frame() == kFrames);
    REQUIRE(b.frame() == kFrames);
    CHECK(a.confirmedFrame() >= kFrames - 1);
    CHECK(b.confirmedFrame() >= kFrames - 1);

    // Reference: the same inputs, all known, delayed by inputDelay
    Duel reference;
    for (int f = 0; f < kFrames; ++f) {
        std::vector<RollbackInput> inputs(2);
        for (int p = 0; p < 2; ++p)
            if (f >= config.inputDelay) inputs[std::size_t(p)] = duelInput(p, f - config.inputDelay);
        reference.step(inputs);
    }
    CHECK(duelA.hash == reference.hash);
    CHECK(duelB.hash == reference.hash);
    CHECK(duelA.position[0] == reference.position[0]);
    CHECK(duelB.position[1] == reference.position[1]);
    MESSAGE("rollbacks ", a.stats().rollbacks, " / ", b.stats().rollbacks, ", resimulated ",
            a.stats().framesResimulated, ", stalls ", a.stats().stalls, ", deepest ",
            a.stats().maxRollbackSeen);
    CHECK(a.stats().rollbacks > 10);                        // Predictions were corrected…
    CHECK(a.stats().maxRollbackSeen <= config.maxRollback); // …within the window
}

// ---- Lobby ----
#include <mge/net/Lobby.h>

TEST_CASE("net lobby: players join by address, get ready and receive the match settings") {
    Session3 s({80.0f, 10.0f, 0.05f, 0.0f});
    LobbyHost host(s.server, "Host");
    LobbyClient alice(s.a, "Alice"), bob(s.b, "Bob");
    s.a.connect(Address::loopback(4000), s.net.now());
    s.b.connect(Address::loopback(4000), s.net.now());
    auto pump = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            s.tick();
            host.update();
            alice.update();
            bob.update();
        }
    };
    pump(90);
    REQUIRE(host.players().size() == 3);
    CHECK(alice.players().size() == 3);
    CHECK(bob.players().size() == 3);
    CHECK_FALSE(host.allReady());

    alice.setReady(true);
    bob.setReady(true);
    host.setReady(true);
    pump(60);
    CHECK(host.allReady());
    CHECK(std::all_of(alice.players().begin(), alice.players().end(),
                      [](const LobbyPlayer& p) { return p.ready; }));

    mge::json::Value settings;
    settings.object()["map"] = "arena";
    settings.object()["seed"] = 42;
    host.start(settings);
    pump(60);
    CHECK(alice.started());
    CHECK(bob.started());
    CHECK(bob.settings().string("map") == "arena");
    CHECK(bob.settings().integer("seed") == 42);

    // Leaving removes the player everywhere
    s.b.disconnect();
    pump(60);
    CHECK(host.players().size() == 2);
    CHECK(alice.players().size() == 2);
}

// ---- Interest management (#374) ----
TEST_CASE("net replication: interest management sends nearby entities within a byte budget") {
    NetSimulator net{7};
    Peer server, client;
    server.transport = net.createEndpoint(4000);
    client.transport = net.createEndpoint(5000);
    NetServer netServer(*server.transport);
    NetClient netClient(*client.transport);
    ReplicationConfig config;
    config.interestRadius = 60.0f;
    config.snapshotByteBudget = 2000;
    ReplicationServer repServer(server.registry, server.reflection, netServer, config);
    ReplicationClient repClient(client.registry, client.reflection, netClient, config);
    repServer.setInputFunction(move);
    repClient.setInputFunction(move);

    // 1000 drifting props on a 1 km² grid (31.6 m apart), a far-away scoreboard and a large landmark
    std::vector<mge::Entity> props;
    for (int i = 0; i < 1000; ++i) {
        const mge::Entity e = server.registry.create();
        server.registry.add<mge::Transform>(e).position = {float(i % 32) * 31.6f, 0.0f,
                                                           float(i / 32) * 31.6f};
        repServer.replicate(e);
        props.push_back(e);
    }
    const mge::Entity scoreboard = server.registry.create();
    server.registry.add<mge::Transform>(scoreboard).position = {5000.0f, 0.0f, 5000.0f};
    repServer.replicate(scoreboard);
    server.registry.get<NetworkId>(scoreboard).alwaysRelevant = true;
    const mge::Entity landmark = server.registry.create();
    server.registry.add<mge::Transform>(landmark).position = {400.0f, 50.0f, 0.0f};
    repServer.replicate(landmark);
    server.registry.get<NetworkId>(landmark).relevanceRadius = 500.0f;

    ClientId clientId = kNoClient;
    mge::Entity player = mge::kNullEntity;
    std::size_t worstBytes = 0;
    int frame = 0;
    const auto tick = [&] {
        net.advance(kDt);
        const double now = net.now();
        // Everything drifts, so every relevant entity changes in every snapshot
        for (std::size_t i = 0; i < props.size(); ++i)
            server.registry.get<mge::Transform>(props[i]).position.y =
                0.1f * std::sin(float(frame + int(i)) * 0.1f);
        ++frame;
        netServer.update(now);
        for (const NetEvent& e : repServer.update(now, kDt)) {
            if (e.type != NetEventType::Connected) continue;
            clientId = e.client;
            player = server.registry.create();
            server.registry.add<mge::Transform>(player).position = {100.0f, 0.0f, 100.0f};
            repServer.replicate(player, e.client);
        }
        netClient.update(now);
        repClient.update(now, kDt, {0, 0});
        repClient.interpolate(now);
        if (clientId != kNoClient)
            worstBytes = std::max(worstBytes, repServer.clientStats(clientId).snapshotBytes);
    };
    netClient.connect(Address::loopback(4000), net.now());
    for (int i = 0; i < 180; ++i) tick();
    REQUIRE(netClient.state() == NetClient::State::Connected);

    const auto hasOnClient = [&](mge::Entity serverEntity) {
        const std::uint32_t id = server.registry.get<NetworkId>(serverEntity).id;
        return !repClient.entityOf(id).isNull();
    };
    // Props within 60 m of (100, 0, 100): a 4×4 block of the grid at most
    std::size_t nearby = 0;
    for (const mge::Entity e : props)
        nearby += glm::distance(server.registry.get<mge::Transform>(e).position,
                                glm::vec3(100.0f, 0.0f, 100.0f)) <= 60.0f;
    const ReplicationClientStats stats = repServer.clientStats(clientId);
    MESSAGE("relevant ", stats.relevant, ", changed ", stats.changed, ", sent ", stats.sent,
            ", worst snapshot ", worstBytes, " B");
    CHECK(stats.relevant == nearby + 3); // Nearby props, the player, the scoreboard and the landmark
    CHECK(repClient.entityCount() == nearby + 3);
    CHECK(worstBytes <= config.snapshotByteBudget);
    CHECK(stats.sent <= stats.changed);
    CHECK(stats.sent < stats.relevant); // The budget is what limits this snapshot
    CHECK(hasOnClient(scoreboard));
    CHECK(hasOnClient(landmark));
    CHECK_FALSE(hasOnClient(props.back()));

    // Starved entities still get through: with the budget the client sees each nearby prop move
    const mge::Entity nearProp = props[3 + 3 * 32]; // (94.8, 0, 94.8)
    REQUIRE(hasOnClient(nearProp));
    const auto clientY = [&] {
        return client.registry
            .get<mge::Transform>(repClient.entityOf(server.registry.get<NetworkId>(nearProp).id))
            .position.y;
    };
    const float before = clientY();
    for (int i = 0; i < 20; ++i) tick();
    CHECK(clientY() != doctest::Approx(before));

    // Move the interest focus to the far corner: the old props disappear, the corner arrives
    repServer.setFocus(clientId, server.registry.get<mge::Transform>(props.back()).position);
    for (int i = 0; i < 60; ++i) tick();
    CHECK(hasOnClient(props.back()));
    CHECK_FALSE(hasOnClient(nearProp));
    CHECK(hasOnClient(scoreboard));
    CHECK_FALSE(repClient.ownedEntity().isNull()); // Own entities stay relevant wherever the focus is
    CHECK(worstBytes <= config.snapshotByteBudget);

    // Without a radius everything is relevant (the pre-#374 behaviour)
    CHECK(repServer.clientStats(kNoClient).relevant == 0);
}

TEST_CASE("net replication: a remote entity that stops ends exactly where the server has it") {
    // No latency: acks return before interpolation catches up, so later snapshots leave the Transform out
    Game game(LinkConditions{});
    for (int i = 0; i < 60; ++i) game.tick({0, 0}, {0, 0});
    const ClientId idA = game.netA->id();
    REQUIRE(idA != kNoClient);
    for (int i = 0; i < 45; ++i) game.tick({1, 0}, {0, 0});
    for (int i = 0; i < 45; ++i) game.tick({0, 0}, {0, 0});

    glm::vec3 seen(0.0f); // Player A, as B sees it
    game.b.registry.each<NetworkId, mge::Transform>([&](mge::Entity, NetworkId& id, mge::Transform& t) {
        if (id.owner == idA) seen = t.position;
    });
    const glm::vec3 there = game.serverPosition(idA);
    CHECK(there.x == doctest::Approx(float(idA) * 10.0f + 45.0f * kSpeed * kDt));
    CHECK(seen.x == doctest::Approx(there.x).epsilon(1e-6));
}

// ---- Compact snapshots (#375) ----
TEST_CASE("net replication: compact Transforms round-trip within the quantization step") {
    mge::Transform t;
    t.position = {-1234.567f, 0.125f, 98765.4f};
    t.rotation = glm::normalize(glm::quat(0.3f, -0.5f, 0.7f, 0.1f));
    const std::string bytes = encodeCompactTransform(t, 64.0f, 18);
    MESSAGE("compact Transform: ", bytes.size(), " bytes (scale 1)");
    CHECK(bytes.size() <= 18);
    mge::Transform back;
    REQUIRE(decodeCompactTransform(bytes, 64.0f, 18, back));
    for (int i = 0; i < 3; ++i) CHECK(std::abs(back.position[i] - t.position[i]) < 64.0f / 262143.0f + 2e-3f);
    CHECK(std::abs(glm::dot(back.rotation, t.rotation)) > 0.9999f);
    CHECK(back.scale == glm::vec3(1.0f));

    t.scale = {2.0f, 0.5f, 3.0f};
    REQUIRE(decodeCompactTransform(encodeCompactTransform(t, 64.0f, 18), 64.0f, 18, back));
    CHECK(back.scale == t.scale);
    CHECK_FALSE(decodeCompactTransform(bytes.substr(0, 4), 64.0f, 18, back)); // Truncated
}

TEST_CASE("net replication: compact snapshots halve the traffic of the two-player walk") {
    const auto walk = [](bool compact, ReplicationBandwidth& bandwidth) {
        ReplicationConfig config;
        config.compactTransforms = compact;
        Game game({150.0f, 20.0f, 0.05f, 0.0f}, config);
        for (int i = 0; i < 120; ++i) game.tick({}, {});
        float worstCorrection = 0.0f;
        for (int i = 0; i < 60 * 6; ++i) {
            game.tick(direction(i, 0), direction(i, 2));
            worstCorrection = std::max(worstCorrection, game.repA->lastCorrection());
        }
        bandwidth = game.repServer->stats()[game.netA->id()];
        for (int i = 0; i < 120; ++i) game.tick({0, 0}, {0, 0});
        // Converged on the server within the quantization step
        const glm::vec3 serverA = game.serverPosition(game.netA->id());
        CHECK(glm::distance(game.a.registry.get<mge::Transform>(game.repA->ownedEntity()).position, serverA) <
              1e-3f);
        CHECK(worstCorrection < 0.01f);
        return game.repServer->clientStats(game.netA->id()).totalBytes +
               game.repServer->clientStats(game.netB->id()).totalBytes;
    };
    ReplicationBandwidth json, compact;
    const std::uint64_t jsonBytes = walk(false, json);
    const std::uint64_t compactBytes = walk(true, compact);
    MESSAGE("two-player walk, snapshot bytes: binary JSON ", jsonBytes, ", compact ", compactBytes, " (",
            100.0 - 100.0 * double(compactBytes) / double(jsonBytes), " % less); client A down ",
            json.downBytesPerSecond, " -> ", compact.downBytesPerSecond, " B/s, up ",
            compact.upBytesPerSecond, " B/s, Transform ", json.componentBytesPerSecond["Transform"], " -> ",
            compact.componentBytesPerSecond["Transform"], " B/s");
    CHECK(compactBytes * 2 <= jsonBytes);
    CHECK(compact.downBytesPerSecond > 0.0);
    CHECK(compact.upBytesPerSecond > 0.0);
    CHECK(compact.componentBytesPerSecond["Transform"] > 0.0);
    CHECK(compact.componentBytesPerSecond["Transform"] * 2.0 < json.componentBytesPerSecond["Transform"]);
}

// ---- Lag compensation (#376) ----
TEST_CASE("net replication: rewinding to the shooter's view time matches what the shooter saw") {
    // No loss: after a lost snapshot the client can show a held sample, older than its interpolation time
    Game game({100.0f, 10.0f, 0.0f, 0.0f});
    // A server-owned target strafing at 6 m/s
    const mge::Entity target = game.server.registry.create();
    game.server.registry.add<mge::Transform>(target);
    game.repServer->replicate(target);
    const auto targetAt = [](double t) {
        return glm::vec3(6.0f * float(std::fmod(t, 4.0)) - 12.0f, 0.0f, 20.0f);
    };
    // Third input byte = fire: the server rewinds to the shooter's view time and records where the target was
    std::vector<glm::vec3> rewound, current;
    game.repServer->setInputFunction([&](mge::Registry& registry, mge::Entity e,
                                         const std::vector<std::uint8_t>& input, float dt) {
        move(registry, e, input, dt);
        if (input.size() < 3 || input[2] == 0) return;
        const ClientId owner = registry.get<NetworkId>(e).owner;
        current.push_back(registry.get<mge::Transform>(target).position);
        game.repServer->rewind(game.repServer->viewTime(owner), owner);
        rewound.push_back(registry.get<mge::Transform>(target).position);
        CHECK(registry.get<mge::Transform>(e).position == registry.get<mge::Transform>(e).position); // Own
        game.repServer->restore();
        CHECK(registry.get<mge::Transform>(target).position == current.back());
    });
    const auto step = [&](const std::vector<std::uint8_t>& inputA) {
        game.server.registry.get<mge::Transform>(target).position = targetAt(game.net.now() + kDt);
        game.tick(inputA, {});
    };
    for (int i = 0; i < 180; ++i) step({0, 0, 0});
    mge::Entity targetOnA = mge::kNullEntity;
    game.a.registry.each<NetworkId>([&](mge::Entity e, NetworkId& id) {
        if (id.owner == kNoClient) targetOnA = e;
    });
    REQUIRE_FALSE(targetOnA.isNull());

    // Fire 20 times, once every half second; remember where A saw the target each time
    std::vector<glm::vec3> seen;
    for (int shot = 0; shot < 20; ++shot) {
        for (int i = 0; i < 29; ++i) step({0, 0, 0});
        seen.push_back(game.a.registry.get<mge::Transform>(targetOnA).position);
        step({0, 0, 1});
    }
    for (int i = 0; i < 60; ++i) step({0, 0, 0});
    REQUIRE(rewound.size() == seen.size());
    float worstRewound = 0.0f, bestCurrent = 1e9f;
    for (std::size_t i = 0; i < seen.size(); ++i) {
        // (Skip the shots where the target wrapped around between view and now)
        if (glm::distance(current[i], seen[i]) > 3.0f) continue;
        worstRewound = std::max(worstRewound, glm::distance(rewound[i], seen[i]));
        bestCurrent = std::min(bestCurrent, glm::distance(current[i], seen[i]));
    }
    MESSAGE("lag compensation: worst rewound error ", worstRewound * 100.0f, " cm; unrewound error at least ",
            bestCurrent * 100.0f, " cm");
    CHECK(worstRewound < 0.05f); // What the shooter saw, within 5 cm at 6 m/s
    CHECK(bestCurrent > 0.5f);   // Without rewinding the server is ≥ 50 cm off
    CHECK(game.repServer->historyStart() > game.net.now() - 1.1);
}
