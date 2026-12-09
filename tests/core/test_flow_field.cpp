#include <doctest/doctest.h>
#include <mge/core/nav/FlowField.h>
#include <mge/core/nav/GridPath.h>

#include <cmath>
#include <string>
#include <vector>

using namespace mge;

namespace {
    // '#' = wall, '~' = mud (cost 4), anything else = ground
    struct AsciiMap {
        std::vector<std::string> rows;
        glm::ivec2 size() const { return {static_cast<int>(rows[0].size()), static_cast<int>(rows.size())}; }
        GridCost cost() const {
            return [this](int x, int y) {
                const char c = rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
                return c == '#' ? 0.0f : (c == '~' ? 4.0f : 1.0f);
            };
        }
    };

    float pathCost(const std::vector<glm::ivec2>& path, const GridCost& cost) {
        float total = 0.0f;
        for (std::size_t i = 1; i < path.size(); i++) {
            const glm::ivec2 d = path[i] - path[i - 1];
            total += cost(path[i].x, path[i].y) * ((d.x != 0 && d.y != 0) ? std::sqrt(2.0f) : 1.0f);
        }
        return total;
    }
}

TEST_CASE("FlowField: distances on an open grid match the octile metric") {
    const AsciiMap map{{"......", "......", "......", "......"}};
    FlowField field;
    REQUIRE(field.build(map.size(), {{0, 0}}, map.cost()));
    CHECK(field.distance({0, 0}) == 0.0f);
    CHECK(field.distance({3, 0}) == doctest::Approx(3.0f));
    CHECK(field.distance({3, 3}) == doctest::Approx(3.0f * std::sqrt(2.0f)));
    CHECK(field.distance({5, 2}) == doctest::Approx(3.0f + 2.0f * std::sqrt(2.0f)));
    CHECK(field.direction({0, 0}) == glm::vec2(0.0f));
    CHECK(field.next({3, 3}) == glm::ivec2(2, 2));
    CHECK(field.direction({3, 0}).x == doctest::Approx(-1.0f));
}

TEST_CASE("FlowField: every traced path is as cheap as A* and goes around walls and mud") {
    const AsciiMap map{{
        "..........",
        ".####.....",
        "....#.~~~.",
        "....#.~#~.",
        "....#.....",
        "....#####.",
        "..........",
    }};
    const glm::ivec2 goal(2, 3);
    FlowField field;
    REQUIRE(field.build(map.size(), {goal}, map.cost()));
    const GridCost cost = map.cost();
    for (int y = 0; y < map.size().y; y++) {
        for (int x = 0; x < map.size().x; x++) {
            const glm::ivec2 start(x, y);
            const std::vector<glm::ivec2> astar = findGridPath(map.size(), start, goal, cost);
            const std::vector<glm::ivec2> traced = field.trace(start);
            CAPTURE(x);
            CAPTURE(y);
            CHECK(astar.empty() == traced.empty());
            if (astar.empty()) continue;
            CHECK(traced.back() == goal);
            CHECK(pathCost(traced, cost) == doctest::Approx(pathCost(astar, cost)));
            CHECK(field.distance(start) == doctest::Approx(pathCost(astar, cost)));
            for (const glm::ivec2& cell : traced) CHECK(cost(cell.x, cell.y) > 0.0f);
        }
    }
}

TEST_CASE("FlowField: unreachable cells, blocked goals and several goals") {
    const AsciiMap map{{
        "...#...",
        "...#...",
        "...#...",
    }};
    FlowField field;
    CHECK_FALSE(field.build(map.size(), {{3, 1}}, map.cost())); // The only goal is a wall
    CHECK_FALSE(field.build(map.size(), {{-1, 0}, {7, 0}}, map.cost()));

    REQUIRE(field.build(map.size(), {{0, 1}}, map.cost()));
    CHECK_FALSE(field.reachable({6, 1}));
    CHECK(field.trace({6, 1}).empty());
    CHECK(field.direction({6, 1}) == glm::vec2(0.0f));
    CHECK(field.next({6, 1}) == glm::ivec2(6, 1));
    CHECK_FALSE(field.reachable({3, 1}));
    CHECK_FALSE(field.reachable({-5, 0}));

    // Two goals, one per side: each cell flows to its own side
    REQUIRE(field.build(map.size(), {{0, 1}, {6, 1}}, map.cost()));
    CHECK(field.direction({2, 1}).x < 0.0f);
    CHECK(field.direction({4, 1}).x > 0.0f);
}

TEST_CASE("FlowField: diagonal rules follow GridPathOptions") {
    const AsciiMap map{{
        "...",
        ".#.",
        "...",
    }};
    FlowField field;
    GridPathOptions orthogonal;
    orthogonal.allowDiagonal = false;
    REQUIRE(field.build(map.size(), {{0, 0}}, map.cost(), orthogonal));
    CHECK(field.distance({2, 2}) == doctest::Approx(4.0f));

    REQUIRE(field.build(map.size(), {{0, 0}}, map.cost())); // No corner cutting past the wall
    const glm::ivec2 step = field.next({1, 2}) - glm::ivec2(1, 2);
    CHECK((step.x == 0 || step.y == 0));
}

TEST_CASE("FlowField: is deterministic") {
    const AsciiMap map{{"........", "..##....", "...#..~.", "........"}};
    FlowField a;
    FlowField b;
    REQUIRE(a.build(map.size(), {{7, 0}, {0, 3}}, map.cost()));
    REQUIRE(b.build(map.size(), {{7, 0}, {0, 3}}, map.cost()));
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 8; x++) CHECK(a.next({x, y}) == b.next({x, y}));
}

TEST_CASE("FlowField: agents following sample() reach the goal without entering walls") {
    const AsciiMap map{{
        "............",
        "..########..",
        "..#......#..",
        "..#..##..#..",
        "..........#.",
        "............",
    }};
    const glm::ivec2 goal(5, 2);
    FlowField field;
    REQUIRE(field.build(map.size(), {goal}, map.cost()));
    const GridCost cost = map.cost();
    const std::vector<glm::vec2> starts = {{0.5f, 0.5f}, {11.5f, 5.5f}, {0.5f, 5.5f}, {11.5f, 0.5f}};
    for (glm::vec2 p : starts) {
        int steps = 0;
        for (; steps < 2000; steps++) {
            const glm::ivec2 cell(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)));
            REQUIRE(cost(cell.x, cell.y) > 0.0f);
            if (cell == goal) break;
            p += field.sample(p) * 0.05f; // Small steps, like an agent at 3 cells/s and 60 Hz
        }
        CHECK(steps < 2000);
    }
}

TEST_CASE("Steering: seek, arrive, separation and steer") {
    using namespace steering;
    CHECK(glm::length(seek({0, 0}, {10, 0}, 3.0f)) == doctest::Approx(3.0f));
    CHECK(seek({1, 1}, {1, 1}, 3.0f) == glm::vec2(0.0f));
    CHECK(arrive({0, 0}, {10, 0}, 4.0f, 2.0f).x == doctest::Approx(4.0f));
    CHECK(arrive({9, 0}, {10, 0}, 4.0f, 2.0f).x == doctest::Approx(2.0f));
    CHECK(arrive({10, 0}, {10, 0}, 4.0f, 2.0f) == glm::vec2(0.0f));

    const glm::vec2 push = separation({0, 0}, {{0, 0}, {0.5f, 0}, {5, 0}}, 1.0f, 2.0f);
    CHECK(push.x == doctest::Approx(-1.0f)); // Only the close neighbour counts; itself is skipped
    CHECK(push.y == 0.0f);

    glm::vec2 v(0.0f);
    v = steer(v, {10, 0}, 5.0f, 3.0f, 0.1f);
    CHECK(v.x == doctest::Approx(0.5f)); // Limited by acceleration
    for (int i = 0; i < 100; i++) v = steer(v, {10, 0}, 5.0f, 3.0f, 0.1f);
    CHECK(glm::length(v) == doctest::Approx(3.0f)); // Clamped to max speed
}
