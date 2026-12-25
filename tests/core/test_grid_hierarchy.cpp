#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/core/nav/GridHierarchy.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

using namespace mge;

namespace {
    using Path = std::vector<glm::ivec2>;

    struct Map {
        glm::ivec2 size{0};
        std::vector<float> costs;

        float at(glm::ivec2 cell) const {
            const bool inside = cell.x >= 0 && cell.y >= 0 && cell.x < size.x && cell.y < size.y;
            return inside ? costs[static_cast<std::size_t>(cell.y * size.x + cell.x)] : 0.0f;
        }
        Path aStar(glm::ivec2 start, glm::ivec2 goal, const GridHierarchyOptions& options) const {
            GridPathOptions same;
            same.allowDiagonal = options.allowDiagonal;
            same.cutCorners = options.cutCorners;
            return findGridPath(size, start, goal, costs.data(), same);
        }
        glm::ivec2 freeCell(Pcg32& rng) const {
            for (;;) {
                const glm::ivec2 cell(static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(size.x))),
                                      static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(size.y))));
                if (at(cell) > 0.0f) return cell;
            }
        }
    };

    Map fill(glm::ivec2 size, const std::function<float(int, int)>& cost) {
        Map map{size, {}};
        for (int y = 0; y < size.y; y++) {
            for (int x = 0; x < size.x; x++) map.costs.push_back(cost(x, y));
        }
        return map;
    }

    Map scattered(glm::ivec2 size, float blocked) {
        Pcg32 rng(7);
        return fill(size, [&](int, int) { return rng.nextFloat01() < blocked ? 0.0f : 1.0f; });
    }

    // Rooms with a door in most of their walls
    Map rooms(glm::ivec2 size, int room) {
        return fill(size, [&](int x, int y) {
            const bool wallX = x % room == 0;
            const bool wallY = y % room == 0;
            if (!wallX && !wallY) return 1.0f;
            if (wallX && wallY) return 0.0f;
            Pcg32 rng(static_cast<std::uint64_t>(x / room * 1000 + y / room), wallX ? 1u : 2u);
            const int door = 1 + static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(room - 1)));
            const bool has = rng.nextFloat01() < 0.8f;
            return has && (wallX ? y % room : x % room) == door ? 1.0f : 0.0f;
        });
    }

    // Ground of several kinds, with a net of roads
    Map ground(glm::ivec2 size) {
        return fill(size, [](int x, int y) {
            if (x % 37 == 5 || y % 41 == 9) return 1.0f;
            const float height =
                std::sin(static_cast<float>(x) * 0.21f) + std::sin(static_cast<float>(y) * 0.17f);
            return height > 1.2f ? 0.0f : height > 0.3f ? 5.5f : height > -0.8f ? 3.0f : 1.5f;
        });
    }

    // Of a path that goes from cell to cell as the options say; -1 when it doesn't
    float costOf(const Path& path, const Map& map, const GridHierarchyOptions& options) {
        float sum = 0.0f;
        for (std::size_t i = 1; i < path.size(); i++) {
            const glm::ivec2 step = path[i] - path[i - 1];
            const glm::ivec2 size = glm::abs(step);
            if (std::max(size.x, size.y) != 1 || !(map.at(path[i]) > 0.0f)) return -1.0f;
            const bool diagonal = size.x + size.y == 2;
            if (diagonal) {
                const int beside = (map.at(path[i - 1] + glm::ivec2(step.x, 0)) > 0.0f ? 1 : 0) +
                                   (map.at(path[i - 1] + glm::ivec2(0, step.y)) > 0.0f ? 1 : 0);
                if (!options.allowDiagonal || beside < (options.cutCorners ? 1 : 2)) return -1.0f;
            }
            sum += map.at(path[i]) * (diagonal ? std::sqrt(2.0f) : 1.0f);
        }
        return sum;
    }

    struct Comparison {
        int found = 0;
        int blocked = 0;
        float worst = 1.0f; // Of the costs, compared with A*
        float mean = 0.0f;
    };

    Comparison compare(const GridHierarchy& hierarchy, const Map& map, int queries, std::uint64_t seed) {
        Comparison result;
        Pcg32 rng(seed);
        GridPathScratch scratch;
        for (int i = 0; i < queries; i++) {
            const glm::ivec2 start = map.freeCell(rng);
            const glm::ivec2 goal = map.freeCell(rng);
            CAPTURE(start.x);
            CAPTURE(start.y);
            CAPTURE(goal.x);
            CAPTURE(goal.y);
            const Path best = map.aStar(start, goal, hierarchy.options());
            const Path path = hierarchy.findPath(start, goal, i % 2 == 0 ? &scratch : nullptr);
            REQUIRE(path.empty() == best.empty());
            REQUIRE(hierarchy.connected(start, goal) == !best.empty());
            if (path.empty()) {
                result.blocked++;
                continue;
            }
            REQUIRE(path.front() == start);
            REQUIRE(path.back() == goal);
            const float cost = costOf(path, map, hierarchy.options());
            const float least = costOf(best, map, hierarchy.options());
            REQUIRE(cost >= least * 0.999f - 1e-3f); // -1: it isn't a way
            const float ratio = start == goal ? 1.0f : cost / least;
            result.worst = std::max(result.worst, ratio);
            result.mean += ratio;
            result.found++;
        }
        result.mean /= static_cast<float>(std::max(result.found, 1));
        return result;
    }
}

TEST_CASE("GridHierarchy: nearly as short as A* on every kind of map") {
    const glm::ivec2 size(230, 170); // The last chunks aren't whole
    const std::pair<const char*, Map> maps[] = {
        {"open", fill(size, [](int, int) { return 1.0f; })},
        {"some obstacles", scattered(size, 0.18f)},
        {"many obstacles", scattered(size, 0.38f)},
        {"small rooms", rooms(size, 9)},
        {"large rooms", rooms(size, 40)},
        {"ground", ground(size)},
    };
    JobSystem jobs(3);
    for (const auto& kind : maps) {
        const Map& map = kind.second;
        for (int rules = 0; rules < 4; rules++) {
            GridHierarchyOptions options;
            options.allowDiagonal = rules != 0;
            options.cutCorners = rules == 2;
            options.chunkSize = rules == 3 ? 12 : 32;
            const GridHierarchy hierarchy(map.size, map.costs, options, &jobs);
            CAPTURE(std::string(kind.first));
            CAPTURE(rules);
            const Comparison seen = compare(hierarchy, map, 25, 100u + static_cast<unsigned>(rules));
            CHECK(seen.found > 5);
            CHECK(seen.worst < (rules == 3 ? 1.12f : 1.05f)); // Small chunks take their toll
            CHECK(seen.mean < (rules == 3 ? 1.02f : 1.004f));
        }
    }
}

TEST_CASE("GridHierarchy: a large map") {
    const Map map = rooms({1024, 1024}, 24);
    JobSystem jobs(3);
    const GridHierarchy hierarchy(map.size, map.costs, {}, &jobs);
    const Comparison seen = compare(hierarchy, map, 8, 5);
    CHECK(seen.found > 3);
    CHECK(seen.worst < 1.03f);
    CHECK(hierarchy.memoryBytes() < std::size_t{12} * 1024 * 1024); // The costs alone are 4 MB
    CHECK(hierarchy.memoryBytes() > std::size_t{4} * 1024 * 1024);
}

TEST_CASE("GridHierarchy: ends, neighbours and small maps") {
    const Map map = fill({70, 40}, [](int x, int y) { return x == 32 && y != 39 ? 0.0f : 1.0f; });
    const GridHierarchy hierarchy(map.size, map.costs);
    CHECK(hierarchy.size() == glm::ivec2(70, 40));
    CHECK(hierarchy.findPath({3, 3}, {3, 3}) == Path{{3, 3}});
    CHECK(hierarchy.findPath({3, 3}, {4, 3}) == Path{{3, 3}, {4, 3}});
    CHECK(hierarchy.findPath({31, 39}, {33, 39}) == Path{{31, 39}, {32, 39}, {33, 39}});
    CHECK(hierarchy.findPath({31, 0}, {33, 0}).size() == 39 + 3 + 39); // Around
    CHECK(hierarchy.findPath({3, 3}, {32, 3}).empty());                // Blocked
    CHECK(hierarchy.findPath({32, 3}, {3, 3}).empty());
    CHECK(hierarchy.findPath({-1, 3}, {3, 3}).empty());
    CHECK(hierarchy.findPath({3, 3}, {3, 40}).empty());
    CHECK_FALSE(hierarchy.connected({32, 3}, {32, 3}));
    CHECK_FALSE(hierarchy.connected({70, 3}, {70, 3}));
    CHECK(hierarchy.cost({31, 0}) == 1.0f);
    CHECK(hierarchy.cost({70, 0}) == 0.0f);

    // In one chunk, but the way leads through others
    const Map wall = fill({64, 64}, [](int x, int y) { return x == 10 && y < 50 ? 0.0f : 1.0f; });
    const GridHierarchy around(wall.size, wall.costs);
    const Path path = around.findPath({9, 2}, {11, 2});
    CHECK(costOf(path, wall, {}) == doctest::Approx(costOf(wall.aStar({9, 2}, {11, 2}, {}), wall, {})));

    // In one chunk, and only there, but so long that the search on the open ground outside gives up
    const Map snake = fill({160, 160}, [](int x, int y) {
        if (x < 64 || y < 64 || x > 95 || y > 95) return 1.0f;
        if (x == 64 && y == 65) return 1.0f;
        if (x == 64 || x == 95 || y == 95) return 0.0f;
        return y % 2 != 0 || x == (y % 4 == 2 ? 94 : 65) ? 1.0f : 0.0f;
    });
    const GridHierarchy inside(snake.size, snake.costs);
    const Path winding = inside.findPath({64, 65}, {65, 93});
    CHECK(winding.size() > 400);
    CHECK(winding.size() == snake.aStar({64, 65}, {65, 93}, {}).size());

    const GridHierarchy one({1, 1}, {1.0f});
    CHECK(one.findPath({0, 0}, {0, 0}) == Path{{0, 0}});
    CHECK(one.portalCount() == 0);
    const GridHierarchy line({200, 1}, std::vector<float>(200, 2.0f));
    CHECK(line.findPath({0, 0}, {199, 0}).size() == 200);

    // Mistakes
    GridHierarchy none({5, 5}, std::vector<float>(24, 1.0f));
    CHECK(none.size() == glm::ivec2(0));
    none.setCost({0, 0}, 1.0f);
    none.update();
    CHECK(none.findPath({0, 0}, {0, 0}).empty());
    CHECK(GridHierarchy({-1, 5}, {}).size() == glm::ivec2(0));
    GridHierarchyOptions tiny;
    tiny.chunkSize = 1;
    CHECK(GridHierarchy({20, 20}, std::vector<float>(400, 1.0f), tiny).options().chunkSize == 8);
}

TEST_CASE("GridHierarchy: portals are at the cheap places of a border") {
    // Two chunks, with a road at y = 3 and a wall on the lower half of the border
    const Map map = fill({64, 32}, [](int x, int y) {
        return x == 32 && y >= 16 ? 0.0f : y == 3 ? 1.0f : 4.0f;
    });
    const GridHierarchy hierarchy(map.size, map.costs);
    CHECK(hierarchy.portalCount() == 4); // Two for every opening of 16 cells, with two sides
    const Path path = hierarchy.findPath({0, 3}, {63, 3});
    CHECK(path.size() == 64);
    CHECK(std::all_of(path.begin(), path.end(), [](glm::ivec2 cell) { return cell.y == 3; }));
}

TEST_CASE("GridHierarchy: changes are the same as a new map") {
    Map map = rooms({150, 130}, 13);
    GridHierarchy hierarchy(map.size, map.costs);
    Pcg32 rng(3);
    for (int round = 0; round < 6; round++) {
        CAPTURE(round);
        const std::size_t portals = hierarchy.portalCount();
        const glm::ivec2 a = map.freeCell(rng);
        const glm::ivec2 b = map.freeCell(rng);
        const Path before = hierarchy.findPath(a, b);
        for (int i = 0; i < 40; i++) {
            const glm::ivec2 cell(static_cast<int>(rng.nextBounded(150)),
                                  static_cast<int>(rng.nextBounded(130)));
            const float cost = rng.nextFloat01() < 0.5f ? 0.0f : 2.0f;
            map.costs[static_cast<std::size_t>(cell.y * map.size.x + cell.x)] = cost;
            hierarchy.setCost(cell, cost);
        }
        hierarchy.setCost({-1, 0}, 0.0f); // Nothing there
        CHECK(hierarchy.portalCount() == portals);
        CHECK(hierarchy.findPath(a, b) == before); // Only with the update
        hierarchy.update();

        const GridHierarchy fresh(map.size, map.costs);
        CHECK(hierarchy.portalCount() == fresh.portalCount());
        for (int i = 0; i < 12; i++) {
            const glm::ivec2 start = map.freeCell(rng);
            const glm::ivec2 goal = map.freeCell(rng);
            CHECK(hierarchy.connected(start, goal) == fresh.connected(start, goal));
            CHECK(hierarchy.findPath(start, goal) == fresh.findPath(start, goal));
        }
    }

    // A wall across the map, and a door in it
    Map open = fill({96, 96}, [](int, int) { return 1.0f; });
    GridHierarchy field(open.size, open.costs);
    for (int y = 0; y < 96; y++) field.setCost({48, y}, 0.0f);
    field.update();
    CHECK_FALSE(field.connected({0, 0}, {95, 95}));
    CHECK(field.findPath({0, 0}, {95, 95}).empty());
    field.setCost({48, 7}, 1.0f);
    field.update();
    const Path path = field.findPath({0, 90}, {95, 90});
    CHECK(std::count(path.begin(), path.end(), glm::ivec2(48, 7)) == 1);
}

TEST_CASE("GridHierarchy: searches on several threads") {
    const Map map = ground({200, 200});
    JobSystem jobs(3);
    const auto hierarchy =
        std::make_shared<const GridHierarchy>(map.size, map.costs, GridHierarchyOptions{}, &jobs);
    const GridHierarchy alone(map.size, map.costs);
    Pcg32 rng(17);
    std::vector<std::pair<glm::ivec2, glm::ivec2>> queries;
    std::vector<std::future<Path>> paths;
    for (int i = 0; i < 24; i++) {
        queries.emplace_back(map.freeCell(rng), map.freeCell(rng));
        paths.push_back(findGridPathAsync(jobs, hierarchy, queries.back().first, queries.back().second));
    }
    for (std::size_t i = 0; i < queries.size(); i++) {
        CHECK(paths[i].get() == alone.findPath(queries[i].first, queries[i].second));
    }
}
