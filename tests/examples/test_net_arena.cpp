#include <doctest/doctest.h>

#include <examples/net_arena/Arena.h>

#include <mge/net/NetSimulator.h>

#include <memory>

namespace {
    struct Match {
        std::size_t shots = 0, confirmed = 0, seen = 0;
    };

    // A server and two bots for `seconds` over a simulated link
    Match play(bool lagCompensation, double seconds, float latencyMs, float loss) {
        mge::net::NetSimulator net(376);
        net.setConditions({latencyMs, 10.0f, loss, 0.0f});
        mge::net::ReplicationConfig config;
        config.compactTransforms = true;
        auto serverTransport = net.createEndpoint(4000);
        arena::Server server(*serverTransport, config);
        server.setLagCompensation(lagCompensation);
        auto t1 = net.createEndpoint(5000);
        auto t2 = net.createEndpoint(5001);
        arena::Bot a(*t1, mge::net::Address::loopback(4000), 1, config);
        arena::Bot b(*t2, mge::net::Address::loopback(4000), 2, config);
        constexpr float kDt = 1.0f / 60.0f;
        for (int i = 0; i < int(seconds * 60.0); ++i) {
            net.advance(kDt);
            server.update(net.now(), kDt);
            a.update(net.now(), kDt);
            b.update(net.now(), kDt);
        }
        CHECK(a.connected());
        CHECK(b.connected());
        CHECK(server.players() == 2);
        return {a.shots() + b.shots(), a.confirmedHits() + b.confirmedHits(), a.localHits() + b.localHits()};
    }
} // namespace

TEST_CASE("net_arena: input bytes round-trip") {
    arena::Input input{0.5f, -1.0f, 2.0f, -0.25f, true};
    const arena::Input back = arena::decodeInput(arena::encodeInput(input));
    CHECK(back.moveX == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(back.moveZ == doctest::Approx(-1.0f));
    CHECK(back.yaw == doctest::Approx(2.0f).epsilon(0.001));
    CHECK(back.pitch == doctest::Approx(-0.25f).epsilon(0.001));
    CHECK(back.fire);
}

TEST_CASE("net_arena: rays hit capsules from the side and miss above") {
    const glm::vec3 feet(0.0f, 0.0f, 5.0f);
    CHECK(arena::rayCapsule({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, feet) ==
          doctest::Approx(5.0f - arena::kRadius).epsilon(0.01));
    CHECK(arena::rayCapsule({0.0f, 2.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, feet) < 0.0f);
    CHECK(arena::rayCapsule({1.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, feet) < 0.0f);
    CHECK(arena::rayCapsule({0.0f, 1.0f, 10.0f}, {0.0f, 0.0f, 1.0f}, feet) < 0.0f); // Behind the origin
}

TEST_CASE("net_arena: lag compensation confirms the hits the shooters saw at 100 ms") {
    const Match compensated = play(true, 20.0, 100.0f, 0.01f);
    const Match uncompensated = play(false, 20.0, 100.0f, 0.01f);
    MESSAGE("20 s at 100 ms: ", compensated.shots, " shots, ", compensated.seen, " hit on screen; confirmed ",
            compensated.confirmed, " with lag compensation, ", uncompensated.confirmed, " without");
    REQUIRE(compensated.shots > 50);
    CHECK(compensated.seen * 10 >= compensated.shots * 9); // The bots aim well
    // Nearly every hit on screen is confirmed; without rewinding, strafing targets are mostly missed
    CHECK(compensated.confirmed * 100 >= compensated.seen * 95);
    CHECK(uncompensated.confirmed * 2 < compensated.confirmed);
}
