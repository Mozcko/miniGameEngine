#include <doctest/doctest.h>
#include <examples/racing/Race.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

using namespace racing;

namespace {

    constexpr float kDt = 1.0f / 60.0f;

    void run(Race& race, float seconds, const std::optional<Controls>& controls) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds / kDt)); ++i) race.step(kDt, controls);
    }

} // namespace

TEST_CASE("Track: a closed road over the ground") {
    const Track track;
    CHECK(track.length() > 600.0f);
    CHECK(track.roadMesh().validate().empty());
    CHECK(track.groundMesh().validate().empty());
    CHECK(glm::distance(track.at(0.0f).position, track.at(track.length()).position) < 1e-2f);
    CHECK(glm::distance(track.at(-5.0f).position, track.at(track.length() - 5.0f).position) < 1e-2f);
    for (float distance = 0.0f; distance < track.length(); distance += 7.3f) {
        CAPTURE(distance);
        const RoadPoint road = track.at(distance);
        CHECK(glm::distance(road.position, track.at(distance + 1.0f).position) ==
              doctest::Approx(1.0f).epsilon(0.02));
        CHECK(std::abs(glm::dot(road.right, road.forward)) < 1e-2f);
        CHECK(std::abs(road.curvature) < 1.0f / (Track::kHalfWidth + 1.0f)); // It doesn't cross itself
        const glm::vec3 place = road.position + road.right * 3.0f;
        CHECK(std::abs(track.nearest(place) - distance) < 0.5f);
        CHECK(track.offset(place, track.nearest(place)) == doctest::Approx(3.0f).epsilon(0.05));
        for (const float side : {-Track::kHalfWidth, 0.0f, Track::kHalfWidth}) {
            const glm::vec3 asphalt = road.position + road.right * side;
            CHECK(track.groundHeight(asphalt.x, asphalt.z) < asphalt.y - 0.2f);
        }
    }
}

TEST_CASE("Race: nobody moves before the start, and who doesn't drive stays there") {
    Race race;
    const auto place = [&] { return race.registry().get<mge::Transform>(race.racer(0).car).position; };
    const glm::vec3 start = place();
    CHECK(race.position(0) == static_cast<int>(kCars));
    run(race, kCountdown - 0.1f, Controls{1.0f, 0.0f, 0.0f});
    CHECK(race.phase() == Phase::Countdown);
    CHECK(glm::distance(glm::vec2(place().x, place().z), glm::vec2(start.x, start.z)) < 0.1f);
    run(race, 4.0f, Controls{});
    CHECK(race.phase() == Phase::Racing);
    CHECK(glm::distance(glm::vec2(place().x, place().z), glm::vec2(start.x, start.z)) < 0.3f);
    CHECK(race.racer(1).progress > 20.0f);
    CHECK(race.lap(0) == 1);
}

TEST_CASE("Race: the drivers finish three laps on the road, without hitting anything that isn't there") {
    Race race;
    float hardest = 0.0f;
    float farthest = 0.0f;
    std::array<glm::vec3, kCars> before{};
    while (!race.racer(0).finish && race.time() < 150.0f) {
        race.step(kDt, std::nullopt);
        for (std::size_t i = 0; i < kCars; ++i) {
            const mge::Entity car = race.racer(i).car;
            const glm::vec3 position = race.registry().get<mge::Transform>(car).position;
            const glm::vec3 velocity = race.registry().get<mge::RigidBody>(car).velocity;
            bool isAlone = true;
            for (std::size_t other = 0; other < kCars; ++other) {
                const glm::vec3 there = race.registry().get<mge::Transform>(race.racer(other).car).position;
                isAlone = isAlone && (other == i || glm::distance(there, position) > 6.0f);
            }
            if (isAlone) hardest = std::max(hardest, glm::length(velocity - before[i]));
            before[i] = velocity;
            farthest = std::max(farthest, std::abs(race.track().offset(position, race.racer(i).distance)));
        }
    }
    CHECK(race.phase() == Phase::Finished);
    CHECK(hardest < 3.0f); // m/s in a step. The seams of the road stopped them at once (#511)
    CHECK(farthest < 15.0f);
    for (std::size_t i = 0; i < kCars; ++i) {
        CAPTURE(i);
        CHECK(race.racer(i).progress > 2.5f * race.track().length());
        REQUIRE(race.racer(i).bestLap);
        CHECK(*race.racer(i).bestLap > 20.0f);
        CHECK(*race.racer(i).bestLap < 40.0f);
    }
    REQUIRE(race.racer(0).finish);
    CHECK(race.lap(0) == kLaps);
    const int position = race.position(0);
    run(race, 5.0f, std::nullopt);
    CHECK(race.position(0) == position); // The others can't pass it any more
}

TEST_CASE("Race: driving backwards over the line and back isn't a lap") {
    Race race;
    run(race, kCountdown + 2.0f, std::nullopt);
    while (race.racer(0).progress < 15.0f) race.step(kDt, std::nullopt);
    CHECK(race.racer(0).laps == 0);
    while (race.racer(0).progress > -5.0f && race.time() < 20.0f) {
        race.step(kDt, Controls{-1.0f, 0.0f, 0.0f});
    }
    REQUIRE(race.racer(0).progress <= -5.0f);
    while (race.racer(0).progress < 5.0f && race.time() < 30.0f) {
        race.step(kDt, Controls{1.0f, 0.0f, 0.0f});
    }
    CHECK(race.racer(0).laps == 0);
    CHECK(race.lap(0) == 1);
    CHECK_FALSE(race.racer(0).bestLap);
}

TEST_CASE("Race: a car that ends up on its roof goes back to the road") {
    Race race;
    run(race, kCountdown + 5.0f, std::nullopt);
    const mge::Entity car = race.racer(0).car;
    auto& transform = race.registry().get<mge::Transform>(car);
    transform.rotation = transform.rotation * glm::angleAxis(3.1f, glm::vec3(0.0f, 0.0f, 1.0f));
    race.registry().get<mge::RigidBody>(car).velocity = glm::vec3(0.0f);
    run(race, 4.0f, Controls{});
    CHECK((transform.rotation * glm::vec3(0.0f, 1.0f, 0.0f)).y > 0.9f);
    CHECK(std::abs(race.track().offset(transform.position, race.racer(0).distance)) < 1.0f);
}
