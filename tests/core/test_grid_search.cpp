// The grid searches of #498 against simple ones: A* has to give the very same paths, Jump Point Search paths
// of the same length, and the open list the order of a priority queue.
#include <doctest/doctest.h>

#include <mge/core/Allocations.h>
#include <mge/core/Random.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/OpenList.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <queue>
#include <stdexcept>
#include <vector>

using namespace mge;

namespace {

    constexpr float kSqrt2 = 1.41421356237f;

    struct OpenNode {
        float f;
        float h;
        std::uint32_t index;

        bool operator>(const OpenNode& other) const {
            if (f != other.f) return f > other.f;
            if (h != other.h) return h > other.h;
            return index > other.index;
        }
    };
    using OpenQueue = std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<>>;

    struct Grid {
        glm::ivec2 size{0, 0};
        std::vector<float> costs;

        std::size_t index(glm::ivec2 cell) const {
            return static_cast<std::size_t>(cell.y * size.x + cell.x);
        }
        bool isFree(glm::ivec2 cell) const {
            return cell.x >= 0 && cell.y >= 0 && cell.x < size.x && cell.y < size.y &&
                   costs[index(cell)] > 0.0f;
        }
        bool canStep(glm::ivec2 from, glm::ivec2 to, const GridPathOptions& options) const {
            const glm::ivec2 step = to - from;
            if (step == glm::ivec2(0) || std::abs(step.x) > 1 || std::abs(step.y) > 1) return false;
            if (!isFree(from) || !isFree(to)) return false;
            if (step.x == 0 || step.y == 0) return true;
            const bool sideX = isFree({to.x, from.y});
            const bool sideY = isFree({from.x, to.y});
            return options.allowDiagonal && (options.cutCorners ? sideX || sideY : sideX && sideY);
        }
        GridCost cost() const {
            return [this](int x, int y) { return costs[index({x, y})]; };
        }
    };

    // A* by the book, as it was before #498
    std::vector<glm::ivec2> simplePath(const Grid& grid, glm::ivec2 start, glm::ivec2 goal,
                                       const GridPathOptions& options) {
        if (!grid.isFree(start) || !grid.isFree(goal)) return {};
        if (start == goal) return {start};
        const auto heuristic = [&](glm::ivec2 cell) {
            const float dx = static_cast<float>(std::abs(cell.x - goal.x));
            const float dy = static_cast<float>(std::abs(cell.y - goal.y));
            if (!options.allowDiagonal) return dx + dy;
            return (dx + dy) + (kSqrt2 - 2.0f) * std::min(dx, dy);
        };
        std::vector<float> best(grid.costs.size(), std::numeric_limits<float>::infinity());
        std::vector<glm::ivec2> cameFrom(grid.costs.size(), glm::ivec2(-1));
        std::vector<char> closed(grid.costs.size(), 0);
        OpenQueue open;
        best[grid.index(start)] = 0.0f;
        open.push({heuristic(start), heuristic(start), static_cast<std::uint32_t>(grid.index(start))});
        int expanded = 0;
        while (!open.empty()) {
            const std::uint32_t index = open.top().index;
            open.pop();
            const glm::ivec2 cell(static_cast<int>(index) % grid.size.x,
                                  static_cast<int>(index) / grid.size.x);
            if (closed[index]) continue;
            if (cell == goal) break;
            closed[index] = 1;
            if (++expanded > options.maxExpanded) return {};
            for (int y = -1; y <= 1; y++) {
                for (int x = -1; x <= 1; x++) {
                    const glm::ivec2 next = cell + glm::ivec2(x, y);
                    if (!grid.canStep(cell, next, options) || closed[grid.index(next)]) continue;
                    const float length = x != 0 && y != 0 ? kSqrt2 : 1.0f;
                    const float tentative = best[index] + grid.costs[grid.index(next)] * length;
                    if (!(tentative < best[grid.index(next)])) continue;
                    best[grid.index(next)] = tentative;
                    cameFrom[grid.index(next)] = cell;
                    const float h = heuristic(next);
                    open.push({tentative + h, h, static_cast<std::uint32_t>(grid.index(next))});
                }
            }
        }
        if (cameFrom[grid.index(goal)].x < 0) return {};
        std::vector<glm::ivec2> path{goal};
        while (path.back() != start) path.push_back(cameFrom[grid.index(path.back())]);
        std::reverse(path.begin(), path.end());
        return path;
    }

    // Walls at random, or rooms with doors; the free cells cost 1, a few different numbers, or anything
    Grid randomGrid(Pcg32& rng, int maxSize) {
        Grid grid;
        grid.size = {1 + static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(maxSize))),
                     1 + static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(maxSize)))};
        const float walls = rng.nextFloat01() * 0.5f;
        const bool rooms = rng.chance(0.3f);
        const std::uint32_t costs = rng.nextBounded(3);
        for (int y = 0; y < grid.size.y; y++) {
            for (int x = 0; x < grid.size.x; x++) {
                float cost = 1.0f;
                if (costs == 1) cost = static_cast<float>(1u << rng.nextBounded(3));
                if (costs == 2) cost = 0.05f + 3.0f * rng.nextFloat01(); // Below 1 h is too high: allowed
                const bool wall = rooms ? (x % 9 == 4 || y % 7 == 3) && rng.chance(0.9f) : rng.chance(walls);
                grid.costs.push_back(wall ? (rng.chance(0.5f) ? 0.0f : -1.0f) : cost);
            }
        }
        return grid;
    }

    glm::ivec2 randomCell(Pcg32& rng, const Grid& grid) {
        glm::ivec2 cell(0);
        for (int tries = 0; tries < 20; tries++) {
            cell = {static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(grid.size.x))),
                    static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(grid.size.y)))};
            if (grid.isFree(cell)) break;
        }
        return cell;
    }

    GridPathOptions randomOptions(Pcg32& rng) {
        GridPathOptions options;
        options.allowDiagonal = rng.chance(0.7f);
        options.cutCorners = rng.chance(0.5f);
        return options;
    }

} // namespace

TEST_CASE("GridSearch: A* gives the same paths as the simple one") {
    Pcg32 rng(498);
    GridPathScratch scratch;
    int found = 0;
    for (int i = 0; i < 600; i++) {
        const Grid grid = randomGrid(rng, i % 20 == 0 ? 150 : 40);
        const glm::ivec2 start = randomCell(rng, grid);
        const glm::ivec2 goal = randomCell(rng, grid);
        GridPathOptions options = randomOptions(rng);
        if (rng.chance(0.2f)) options.maxExpanded = static_cast<int>(rng.nextBounded(200));
        CAPTURE(i);
        CAPTURE(grid.size.x);
        CAPTURE(grid.size.y);
        const std::vector<glm::ivec2> expected = simplePath(grid, start, goal, options);
        REQUIRE(findGridPath(grid.size, start, goal, grid.costs.data(), options, &scratch) == expected);
        REQUIRE(findGridPath(grid.size, start, goal, grid.cost(), options) == expected);
        if (!expected.empty()) found++;
    }
    CHECK(found > 300);
}

TEST_CASE("GridSearch: Jump Point Search paths are as short as those of A*") {
    Pcg32 rng(2011);
    GridPathScratch scratch;
    int found = 0;
    for (int i = 0; i < 900; i++) {
        // Often larger than the blocks of 64 cells that it reads
        Grid grid = randomGrid(rng, i % 3 == 0 ? 150 : 40);
        const glm::ivec2 start = randomCell(rng, grid);
        const glm::ivec2 goal = randomCell(rng, grid);
        GridPathOptions options = randomOptions(rng);
        options.uniformCost = true;
        CAPTURE(i);
        CAPTURE(grid.size.x);
        CAPTURE(grid.size.y);
        CAPTURE(options.allowDiagonal);
        CAPTURE(options.cutCorners);
        const std::vector<glm::ivec2> path =
            findGridPath(grid.size, start, goal, grid.costs.data(), options, &scratch);
        REQUIRE(findGridPath(grid.size, start, goal, grid.cost(), options) == path);

        for (float& cost : grid.costs) cost = std::min(cost, 0.0f) < cost ? 1.0f : 0.0f; // What it counts
        const std::vector<glm::ivec2> shortest = simplePath(grid, start, goal, options);
        REQUIRE(path.empty() == shortest.empty());
        if (path.empty()) continue;
        found++;
        REQUIRE(path.front() == start);
        REQUIRE(path.back() == goal);
        const auto diagonals = [](const std::vector<glm::ivec2>& cells) {
            int count = 0;
            for (std::size_t k = 1; k < cells.size(); k++) {
                count += cells[k].x != cells[k - 1].x && cells[k].y != cells[k - 1].y ? 1 : 0;
            }
            return count;
        };
        // Lengths of a + b√2 are only the same with the same a and b
        REQUIRE(path.size() == shortest.size());
        REQUIRE(diagonals(path) == diagonals(shortest));
        for (std::size_t k = 1; k < path.size(); k++) REQUIRE(grid.canStep(path[k - 1], path[k], options));
    }
    CHECK(found > 450);
}

TEST_CASE("GridSearch: Jump Point Search crosses open ground, along edges and through corners") {
    // Sizes around the 64 cells of a word, and paths in all directions
    GridPathOptions options;
    options.uniformCost = true;
    for (const int side : {1, 2, 63, 64, 65, 128, 129}) {
        const std::vector<float> open(static_cast<std::size_t>(side * side), 1.0f);
        const int last = side - 1;
        for (const bool diagonal : {true, false}) {
            options.allowDiagonal = diagonal;
            for (const glm::ivec2 goal : {glm::ivec2(last, last), glm::ivec2(0, last), glm::ivec2(last, 0),
                                          glm::ivec2(last / 2, last)}) {
                CAPTURE(side);
                CAPTURE(goal.x);
                CAPTURE(goal.y);
                const std::size_t steps =
                    static_cast<std::size_t>(diagonal ? std::max(goal.x, goal.y) : goal.x + goal.y);
                CHECK(findGridPath({side, side}, {0, 0}, goal, open.data(), options).size() == steps + 1);
                CHECK(findGridPath({side, side}, goal, {0, 0}, open.data(), options).size() == steps + 1);
            }
        }
    }
    // A single row and a single column
    const std::vector<float> line(200, 1.0f);
    CHECK(findGridPath({200, 1}, {3, 0}, {199, 0}, line.data(), options).size() == 197);
    CHECK(findGridPath({1, 200}, {0, 199}, {0, 0}, line.data(), options).size() == 200);
}

TEST_CASE("GridSearch: maxExpanded gives up in both searches") {
    // A spiral-like corridor: every turn is a jump point
    Grid grid;
    grid.size = {21, 21};
    grid.costs.assign(21 * 21, 1.0f);
    for (int y = 1; y < 21; y += 2) {
        for (int x = 0; x < 21; x++) {
            if (x != (y % 4 == 1 ? 20 : 0)) grid.costs[grid.index({x, y})] = 0.0f;
        }
    }
    GridPathOptions options;
    for (const bool uniform : {false, true}) {
        options.uniformCost = uniform;
        options.maxExpanded = 100000;
        const std::size_t length =
            findGridPath(grid.size, {0, 0}, {20, 20}, grid.costs.data(), options).size();
        CHECK(length == 21 * 11 + 10);
        options.maxExpanded = 5;
        CHECK(findGridPath(grid.size, {0, 0}, {20, 20}, grid.costs.data(), options).empty());
    }
}

TEST_CASE("GridSearch: the cost function is asked once per cell, and only near the search") {
    // A room with a wall across it, in a corner of a large map
    const glm::ivec2 size(300, 300);
    std::vector<int> calls(static_cast<std::size_t>(size.x * size.y), 0);
    const GridCost cost = [&](int x, int y) {
        calls[static_cast<std::size_t>(y * size.x + x)]++;
        return x == 0 || y == 0 || x == 50 || y == 50 || (x == 25 && y > 5) ? 0.0f : 1.0f;
    };
    GridPathOptions options;
    for (const bool uniform : {false, true}) {
        options.uniformCost = uniform;
        std::fill(calls.begin(), calls.end(), 0);
        REQUIRE(findGridPath(size, {15, 20}, {35, 20}, cost, options).size() > 20);
        calls[20 * 300 + 15] = calls[20 * 300 + 35] = 1; // Both ends are checked beforehand
        CHECK(*std::max_element(calls.begin(), calls.end()) == 1);
        const auto asked = calls.size() - static_cast<std::size_t>(std::count(calls.begin(), calls.end(), 0));
        // Jump Point Search reads blocks of 64 × 64 cells, with the ones around
        CHECK(asked <= (uniform ? 128 * 128 : 51 * 51));
    }
}

TEST_CASE("GridSearch: a scratch survives other sizes, exceptions and searches inside the cost function") {
    GridPathScratch scratch;
    CHECK(scratch.memoryBytes() < 1000);
    const std::vector<float> open(100 * 100, 1.0f);
    GridPathOptions options;
    for (const bool uniform : {false, true}) {
        options.uniformCost = uniform;
        const auto search = [&](glm::ivec2 size) {
            return findGridPath(size, {0, 0}, size - 1, open.data(), options, &scratch).size();
        };
        CHECK(search({100, 100}) == 100);
        CHECK(search({7, 30}) == 30);
        CHECK(search({100, 100}) == 100);

        const GridCost fails = [](int x, int) {
            if (x == 20) throw std::runtime_error("no such cell");
            return 1.0f;
        };
        CHECK_THROWS_AS(findGridPath({100, 100}, {0, 0}, {99, 99}, fails, options, &scratch),
                        std::runtime_error);
        CHECK_THROWS_AS(findGridPath({100, 100}, {0, 0}, {99, 99}, fails, options), std::runtime_error);
        CHECK(search({100, 100}) == 100);

        // Cells are free when a path crosses their room: each one searches as well, without a scratch
        const GridCost rooms = [&](int x, int y) {
            const std::vector<float> room = {1.0f, (x + y) % 3 == 0 ? 0.0f : 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
            return findGridPath({3, 2}, {0, 0}, {2, 0}, room.data()).size() == 3 ? 1.0f : 2.0f;
        };
        CHECK(findGridPath({20, 20}, {0, 0}, {19, 19}, rooms, options).size() >= 20);
    }
    CHECK(scratch.memoryBytes() > 100 * 100 * 8);
    GridPathScratch moved = std::move(scratch);
    CHECK(moved.memoryBytes() > 100 * 100 * 8);
    CHECK(findGridPath({100, 100}, {0, 0}, {99, 99}, open.data(), options, &moved).size() == 100);
    CHECK(findGridPath({9, 9}, {0, 0}, {8, 8}, open.data(), options, &scratch).size() == 9); // Starts over
}

TEST_CASE("GridSearch: warm searches only allocate the path") {
    if (!countsAllocations()) return;
    Pcg32 rng(5);
    Grid grid;
    grid.size = {120, 90};
    for (int i = 0; i < 120 * 90; i++) grid.costs.push_back(rng.chance(0.2f) ? 0.0f : 1.0f);
    grid.costs.front() = grid.costs.back() = 1.0f;
    GridPathOptions options;
    for (const bool uniform : {false, true}) {
        options.uniformCost = uniform;
        const auto search = [&] {
            return findGridPath(grid.size, {0, 0}, {119, 89}, grid.costs.data(), options).size();
        };
        REQUIRE(search() > 100);
        const std::uint64_t before = threadAllocations().count;
        search();
        CHECK(threadAllocations().count - before == 1);
    }
}

TEST_CASE("OpenList: the order of a priority queue") {
    Pcg32 rng(77);
    const auto everything = [](float, float, std::uint32_t) { return true; };
    for (const int positionBits : {1, 8, 16, 24, 31, 32}) {
        nav_detail::OpenList open;
        for (int round = 0; round < 40; round++) {
            CAPTURE(positionBits);
            CAPTURE(round);
            const float first = rng.nextFloat01() * 400.0f;
            const float spread = std::pow(10.0f, rng.nextFloat01() * 7.0f - 4.0f);
            open.reset(first, positionBits);
            OpenQueue expected;
            const auto push = [&](float f, float h, std::uint32_t position) {
                open.push(f, h, position);
                expected.push({f, h, position});
            };
            push(first, first, 0);
            float now = first;
            for (int i = 0; i < 2000 && !expected.empty(); i++) {
                std::uint32_t position = 0;
                REQUIRE(open.pop(position, everything));
                REQUIRE(position == expected.top().index);
                now = expected.top().f;
                expected.pop();
                // Like the neighbours of a cell: mostly a bit further, now and then nearer or far away
                const std::uint32_t count = i < 1500 ? rng.nextBounded(4) : 0;
                for (std::uint32_t k = 0; k < count || (expected.empty() && i < 1500); k++) {
                    float f = now + spread * rng.nextFloat01();
                    if (rng.chance(0.1f)) f = now;
                    if (rng.chance(0.05f)) f = now * rng.nextFloat01();
                    if (rng.chance(0.02f)) f = now * 100.0f;
                    const float h = rng.chance(0.3f) ? 0.0f : f * rng.nextFloat01();
                    push(f, h, static_cast<std::uint32_t>(rng.nextU32() >> (32 - positionBits)));
                }
            }
            std::uint32_t position = 0;
            while (!expected.empty()) {
                REQUIRE(open.pop(position, everything));
                REQUIRE(position == expected.top().index);
                expected.pop();
            }
            REQUIRE_FALSE(open.pop(position, everything));
        }
    }
}
