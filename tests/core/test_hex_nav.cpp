#include <doctest/doctest.h>
#include <mge/core/Jobs.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/HexGrid.h>
#include <mge/core/nav/NavAgent.h>

#include <cmath>
#include <set>
#include <utility>
#include <vector>

using namespace mge;

TEST_CASE("Hex: distance, neighbours and range") {
    CHECK(hexDistance({0, 0}, {0, 0}) == 0);
    for (const glm::ivec2& d : kHexDirections) CHECK(hexDistance({0, 0}, d) == 1);
    CHECK(hexDistance({0, 0}, {3, -1}) == 3);
    CHECK(hexDistance({-2, 1}, {2, -3}) == 4);

    const std::vector<glm::ivec2> range = hexesInRange({1, 1}, 2);
    CHECK(range.size() == 19); // 1 + 6 + 12
    std::set<std::pair<int, int>> unique;
    for (const glm::ivec2& h : range) {
        CHECK(hexDistance(h, {1, 1}) <= 2);
        unique.insert({h.x, h.y});
    }
    CHECK(unique.size() == range.size());
    CHECK(hexesInRange({0, 0}, -1).empty());
}

TEST_CASE("Hex: point conversion round-trips for both orientations") {
    for (HexOrientation o : {HexOrientation::PointyTop, HexOrientation::FlatTop}) {
        for (const glm::ivec2& h : hexesInRange({0, 0}, 4)) {
            const glm::vec2 centre = hexToPoint(h, 10.0f, o);
            CHECK(pointToHex(centre, 10.0f, o) == h);
            // Points well inside the hex map back to it too
            CHECK(pointToHex(centre + glm::vec2(3.0f, -2.0f), 10.0f, o) == h);
        }
    }
    CHECK(hexToPoint({1, 0}, 1.0f).x == doctest::Approx(std::sqrt(3.0f)));
    CHECK(hexToPoint({0, 1}, 1.0f, HexOrientation::FlatTop).y == doctest::Approx(std::sqrt(3.0f)));
}

TEST_CASE("Hex A*: shortest paths around walls, costs, and no path") {
    // Map: radius-5 disc, wall of hexes with q == 1 except at r == 4
    const GridCost cost = [](int q, int r) {
        if (hexDistance({q, r}, {0, 0}) > 5) return 0.0f;
        if (q == 1 && r != 4) return 0.0f;
        if (q == -1 && r == 0) return 5.0f; // Expensive hex
        return 1.0f;
    };
    const std::vector<glm::ivec2> open = findHexPath({0, 0}, {0, 3}, cost);
    REQUIRE(open.size() == 4);
    CHECK(open.front() == glm::ivec2(0, 0));
    CHECK(open.back() == glm::ivec2(0, 3));
    for (std::size_t i = 1; i < open.size(); i++) CHECK(hexDistance(open[i - 1], open[i]) == 1);

    const std::vector<glm::ivec2> around = findHexPath({0, 0}, {2, -1}, cost);
    REQUIRE_FALSE(around.empty());
    for (const glm::ivec2& h : around) CHECK(cost(h.x, h.y) > 0.0f);
    CHECK(around.size() > static_cast<std::size_t>(hexDistance({0, 0}, {2, -1}) + 1)); // Detour via r == 4

    CHECK(findHexPath({0, 0}, {1, 0}, cost).empty()); // Goal is a wall
    CHECK(findHexPath({0, 0}, {9, 0}, cost).empty()); // Outside the map
    GridPathOptions tight;
    tight.maxExpanded = 3;
    CHECK(findHexPath({0, 0}, {2, -1}, cost, tight).empty());
    CHECK(findHexPath({0, 0}, {2, -1}, cost) == around); // Deterministic
}

TEST_CASE("findGridPathAsync returns the same path on a worker") {
    JobSystem jobs(2);
    const GridCost cost = [](int x, int y) { return (x == 3 && y < 6) ? 0.0f : 1.0f; };
    auto future = findGridPathAsync(jobs, {8, 8}, {0, 0}, {7, 0}, cost);
    CHECK(future.get() == findGridPath({8, 8}, {0, 0}, {7, 0}, cost));
}

TEST_CASE("NavAgents follow a flow field to the goal, around a wall, without stacking") {
    // 20 × 12 cells of 0.5 world units, wall at x == 10 except a gap at the bottom
    const glm::ivec2 size(20, 12);
    const GridCost cost = [](int x, int y) { return (x == 10 && y < 9) ? 0.0f : 1.0f; };
    FlowField field;
    REQUIRE(field.build(size, {{17, 2}, {18, 2}, {17, 3}, {18, 3}}, cost));
    const NavGridMapping mapping{{-5.0f, -3.0f}, 0.5f};

    World world;
    auto& reg = world.registry();
    std::vector<Entity> agents;
    for (int i = 0; i < 12; i++) {
        const Entity e = reg.create();
        Transform t;
        const glm::vec2 cell(1.5f + static_cast<float>(i % 4), 1.5f + static_cast<float>(i / 4));
        t.position = mapping.toWorld(cell, 1.0f);
        reg.add<Transform>(e, t);
        NavAgent agent;
        agent.maxSpeed = 2.0f;
        agent.radius = 0.15f;
        reg.add<NavAgent>(e, agent);
        agents.push_back(e);
    }
    addNavAgentSystem(world, field, mapping);

    int arrived = 0;
    for (int step = 0; step < 60 * 30 && arrived < 12; step++) {
        world.run(SystemPhase::Fixed, 1.0f / 60.0f);
        arrived = 0;
        for (Entity e : agents) {
            const glm::vec3 p = reg.get<Transform>(e).position;
            const glm::vec2 g = mapping.toGrid(p);
            const glm::ivec2 c(static_cast<int>(std::floor(g.x)), static_cast<int>(std::floor(g.y)));
            REQUIRE(cost(c.x, c.y) > 0.0f); // Never inside the wall
            CHECK(p.y == 1.0f);             // Height untouched
            // Close enough to the goal area
            if (field.distance(c) <= 2.0f) arrived++;
        }
    }
    CHECK(arrived == 12);

    // Separation: no two agents on the same spot
    for (std::size_t i = 0; i < agents.size(); i++) {
        for (std::size_t j = i + 1; j < agents.size(); j++) {
            const glm::vec3 a = reg.get<Transform>(agents[i]).position;
            const glm::vec3 b = reg.get<Transform>(agents[j]).position;
            CHECK(glm::length(glm::vec2(a.x - b.x, a.z - b.z)) > 0.05f);
        }
    }
}
