#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/core/nav/NavVolume.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <queue>
#include <string>
#include <tuple>
#include <vector>

using namespace mge;

namespace {
    using Solid = std::function<bool(const glm::ivec3&)>;

    // A value for each cell of a box
    template <typename T> struct Cells {
        Cells(glm::ivec3 cells, T value)
            : size(cells), values(static_cast<std::size_t>(cells.x * cells.y * cells.z), value) {}
        bool inside(const glm::ivec3& c) const {
            return c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < size.x && c.y < size.y && c.z < size.z;
        }
        T& at(const glm::ivec3& c) {
            return values[static_cast<std::size_t>((c.z * size.y + c.y) * size.x + c.x)];
        }

        glm::ivec3 size;
        std::vector<T> values;
    };

    template <typename Visit> void forCells(glm::ivec3 first, glm::ivec3 last, const Visit& visit) {
        for (int z = first.z; z <= last.z; z++) {
            for (int y = first.y; y <= last.y; y++) {
                for (int x = first.x; x <= last.x; x++) visit(glm::ivec3(x, y, z));
            }
        }
    }

    // Free for an agent: not solid, and nothing solid is closer than its radius
    Cells<char> slowlyFree(const Solid& isSolid, glm::ivec3 size, float radius) {
        Cells<char> free(size, 1);
        const int reach = static_cast<int>(std::ceil(radius)) + 1;
        std::vector<glm::ivec3> around;
        forCells(glm::ivec3(-reach), glm::ivec3(reach), [&](const glm::ivec3& away) {
            const glm::vec3 gap = glm::max(glm::abs(glm::vec3(away)) - 1.0f, glm::vec3(0.0f));
            if (away == glm::ivec3(0) || glm::length(gap) < radius) around.push_back(away);
        });
        forCells(glm::ivec3(0), size - 1, [&](const glm::ivec3& cell) {
            if (!isSolid(cell)) return;
            for (const glm::ivec3& away : around) {
                if (free.inside(cell + away)) free.at(cell + away) = 0;
            }
        });
        return free;
    }

    // Every place on the path, a bit apart, is free
    bool isClear(const NavVolume& volume, const NavPath& path) {
        for (std::size_t i = 1; i < path.points.size(); i++) {
            const float length = glm::distance(path.points[i - 1], path.points[i]);
            const int steps = static_cast<int>(length / volume.settings().cellSize * 20.0f) + 1;
            for (int k = 0; k <= steps; k++) {
                const float part = static_cast<float>(k) / static_cast<float>(steps);
                if (!volume.isFree(glm::mix(path.points[i - 1], path.points[i], part))) return false;
            }
        }
        return true;
    }

    // The shortest way from cell to cell in all 26 directions, or a negative number
    float cellPath(Cells<char>& free, glm::ivec3 from, glm::ivec3 to) {
        Cells<float> best(free.size, 1e30f);
        using Item = std::tuple<float, int, int, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
        best.at(from) = 0.0f;
        open.push({0.0f, from.x, from.y, from.z});
        while (!open.empty()) {
            const auto [distance, x, y, z] = open.top();
            const glm::ivec3 cell(x, y, z);
            const float here = distance;
            open.pop();
            if (cell == to) return here;
            if (here > best.at(cell)) continue;
            forCells(glm::ivec3(-1), glm::ivec3(1), [&](const glm::ivec3& step) {
                const glm::ivec3 next = cell + step;
                if (!free.inside(next)) return;
                const float reached = here + glm::length(glm::vec3(step));
                if (reached >= best.at(next)) return;
                for (int some = 1; some < 8; some++) {
                    if (free.at(cell + step * glm::ivec3(some & 1, some >> 1 & 1, some >> 2)) == 0) return;
                }
                best.at(next) = reached;
                open.push({reached, next.x, next.y, next.z});
            });
        }
        return -1.0f;
    }

    // Boxes in the air
    Solid boxes(glm::ivec3 size, int count, std::uint64_t seed) {
        std::vector<std::pair<glm::ivec3, glm::ivec3>> all;
        Pcg32 rng(seed);
        const auto below = [&](int n) {
            return static_cast<int>(rng.nextBounded(static_cast<std::uint32_t>(n)));
        };
        for (int i = 0; i < count; i++) {
            glm::ivec3 low;
            glm::ivec3 high;
            for (int axis = 0; axis < 3; axis++) {
                low[axis] = below(size[axis]);
                high[axis] = low[axis] + 2 + below(9);
            }
            all.emplace_back(low, high);
        }
        return [all = std::move(all)](const glm::ivec3& c) {
            return std::any_of(all.begin(), all.end(), [&](const auto& box) {
                return glm::all(glm::greaterThanEqual(c, box.first)) &&
                       glm::all(glm::lessThan(c, box.second));
            });
        };
    }
}

TEST_CASE("NavVolume: what is free, for agents of several sizes") {
    const glm::ivec3 size(70, 21, 37);
    Cells<char> all(size, 0); // Boxes, and single cells
    const Solid some = boxes(size, 10, 3);
    Pcg32 rng(17);
    forCells(glm::ivec3(0), size - 1,
             [&](const glm::ivec3& cell) { all.at(cell) = some(cell) || rng.nextBounded(400) == 0 ? 1 : 0; });
    const Solid solid = [&all](const glm::ivec3& cell) { return all.at(cell) != 0; };
    JobSystem jobs(2);
    for (const float radius : {0.0f, 0.6f, 1.5f, 2.4f}) {
        CAPTURE(radius);
        NavVolumeSettings settings;
        settings.origin = {-3.0f, 10.0f, 4.0f};
        settings.cellSize = 0.5f;
        settings.agentRadius = radius * settings.cellSize;
        const NavVolume volume(size, solid, settings, &jobs);
        Cells<char> expected = slowlyFree(solid, size, radius);
        int wrong = 0;
        forCells(glm::ivec3(-1), size, [&](const glm::ivec3& cell) {
            const glm::vec3 centre = settings.origin + (glm::vec3(cell) + 0.5f) * settings.cellSize;
            const bool isFree = expected.inside(cell) && expected.at(cell) != 0;
            wrong += volume.isFree(centre) != isFree || volume.cellAt(centre) != cell ? 1 : 0;
        });
        const auto free = std::count(expected.values.begin(), expected.values.end(), 1);
        CHECK(wrong == 0);
        CHECK(free > 1000);
    }
}

TEST_CASE("NavVolume: flies around obstacles") {
    // A wall across a hall, with a window
    const glm::ivec3 size(64, 32, 32);
    const auto wall = [](const glm::ivec3& c) {
        const bool window = c.y >= 20 && c.y < 23 && c.z >= 6 && c.z < 9;
        return c.x >= 30 && c.x < 32 && !window;
    };
    const NavVolume volume(size, wall);
    const glm::vec3 start(4.5f, 3.5f, 25.5f);
    const glm::vec3 end(60.5f, 5.5f, 24.5f);
    const NavPath path = volume.findPath(start, end);
    REQUIRE(path.found());
    CHECK(path.points.front() == start);
    CHECK(path.points.back() == end);
    CHECK(path.links == std::vector<int>(path.points.size(), -1));
    CHECK(isClear(volume, path));
    // The shortest way touches the lower edge of the window, on the side of both ends
    const float shortest =
        glm::distance(start, {30.0f, 20.0f, 9.0f}) + 2.0f + glm::distance({32.0f, 20.0f, 9.0f}, end);
    CHECK(path.length() > shortest);
    CHECK(path.length() < shortest * 1.003f);
    CHECK(path.points.size() <= 5);

    // An agent that doesn't fit
    NavVolumeSettings wide;
    wide.agentRadius = 1.5f;
    CHECK_FALSE(NavVolume(size, wall, wide).findPath(start, end).found());
    wide.agentRadius = 1.0f; // It has the middle of the window
    const NavVolume narrow(size, wall, wide);
    const NavPath middle = narrow.findPath(start, end);
    REQUIRE(middle.found());
    CHECK(isClear(narrow, middle));
    CHECK(middle.length() > path.length());

    // Straight on
    const NavPath straight = volume.findPath(start, {20.0f, 30.0f, 2.0f});
    CHECK(straight.points == std::vector<glm::vec3>{start, {20.0f, 30.0f, 2.0f}});

    // Without pulling it tight, the way goes from cube to cube
    NavQueryOptions loose;
    loose.shortcut = false;
    const NavPath cubes = volume.findPath(start, end, loose);
    CHECK(isClear(volume, cubes));
    CHECK(cubes.length() > path.length());
    CHECK(cubes.points.size() > path.points.size());
    loose.maxExpanded = 3;
    CHECK_FALSE(volume.findPath(start, end, loose).found());

    // Little memory for open space
    CHECK(volume.memoryBytes() < std::size_t{64} * 32 * 32 / 2);

    // It can be followed like the path of a navmesh
    std::size_t cursor = 1;
    glm::vec3 position = path.points.front();
    int steps = 0;
    while (!advanceAlongPath(path, cursor, position, 0.5f) && steps < 1000) {
        CHECK(volume.isFree(position));
        steps++;
    }
    CHECK(position == end);
}

TEST_CASE("NavVolume: about as short as the best way") {
    const glm::ivec3 size(48, 40, 44);
    float sum = 0.0f;
    int count = 0;
    for (std::uint64_t seed = 1; seed <= 3; seed++) {
        const Solid solid = boxes(size, 90, seed);
        const NavVolume volume(size, solid);
        Cells<char> free = slowlyFree(solid, size, 0.0f);
        Pcg32 rng(seed);
        for (int i = 0; i < 6; i++) {
            const auto place = [&] {
                for (;;) {
                    const glm::ivec3 cell(static_cast<int>(rng.nextBounded(48)),
                                          static_cast<int>(rng.nextBounded(40)),
                                          static_cast<int>(rng.nextBounded(44)));
                    if (volume.isFree(glm::vec3(cell) + 0.5f)) return cell;
                }
            };
            const glm::ivec3 from = place();
            const glm::ivec3 to = place();
            const NavPath path = volume.findPath(glm::vec3(from) + 0.5f, glm::vec3(to) + 0.5f);
            const float cells = cellPath(free, from, to);
            CAPTURE(seed);
            CAPTURE(i);
            REQUIRE(path.found() == (cells >= 0.0f));
            if (!path.found() || from == to) continue;
            CHECK(isClear(volume, path));
            CHECK(path.length() >= glm::distance(glm::vec3(from), glm::vec3(to)) * 0.9999f);
            CHECK(path.length() <= cells * 1.05f); // That one only turns by 45 degrees
            sum += path.length() / cells;
            count++;
        }
    }
    CHECK(count > 12);
    CHECK(sum / static_cast<float>(count) < 0.923f); // Pulled tight
}

TEST_CASE("NavVolume: ends that aren't free, and no way") {
    const glm::ivec3 size(40, 40, 40);
    // A closed box around the end, thicker below
    const auto shell = [](const glm::ivec3& c) {
        const glm::ivec3 away = glm::abs(c - glm::ivec3(30, 30, 30));
        return std::max({away.x, away.y, away.z}) == 4;
    };
    NavVolume volume(size, shell);
    const glm::vec3 start(2.5f);
    const glm::vec3 inside(30.5f);
    CHECK_FALSE(volume.findPath(start, inside).found());
    CHECK_FALSE(volume.findPath(inside, start).found());
    CHECK(volume.findPath(inside, inside + 1.5f).found());

    // In the shell: to the nearest side
    const glm::vec3 wall(26.2f, 30.5f, 30.5f);
    NavPath path = volume.findPath(start, wall);
    REQUIRE(path.found());
    CHECK(glm::distance(path.points.back(), wall) < 0.3f);
    CHECK(volume.isFree(path.points.back()));
    NavQueryOptions options;
    options.maxSnapDistance = 0.1f;
    CHECK_FALSE(volume.findPath(start, wall, options).found());
    CHECK_FALSE(volume.findPath(wall, start, options).found());
    CHECK(volume.findPath({-1.0f, 5.0f, 5.0f}, start).points.front().x == doctest::Approx(0.05f)); // Outside
    CHECK_FALSE(volume.findPath({-5.0f, 5.0f, 5.0f}, start).found());
    NavVolumeSettings small;
    small.cellSize = 0.25f;
    CHECK(NavVolume(size, shell, small).findPath({-1.9f, 1.0f, 1.0f}, glm::vec3(1.0f)).found());

    // Open it
    volume.setSolid({30, 30, 34}, false);
    CHECK_FALSE(volume.findPath(start, inside).found()); // Only with the update
    volume.update();
    path = volume.findPath(start, inside);
    REQUIRE(path.found());
    CHECK(isClear(volume, path));
    CHECK(path.length() > glm::distance(start, inside) + 8.0f);

    // Mistakes
    CHECK_FALSE(NavVolume().findPath(start, inside).found());
    CHECK_FALSE(NavVolume().isFree(start));
    CHECK(NavVolume().isSolid({0, 0, 0}));
    CHECK(NavVolume().raycast(start, inside).hit);
    CHECK(NavVolume({0, 4, 4}, shell).size() == glm::ivec3(0));
    CHECK(NavVolume({4, 2000, 4}, shell).size() == glm::ivec3(0));
    NavVolumeSettings flat;
    flat.cellSize = 0.0f;
    CHECK(NavVolume({4, 4, 4}, shell, flat).size() == glm::ivec3(0));
}

TEST_CASE("NavVolume: rays") {
    const NavVolume volume({32, 32, 32},
                           [](const glm::ivec3& c) { return c.x == 20 || (c.x == 10 && c.y == 10); });
    NavRaycastHit hit = volume.raycast({1.5f, 5.5f, 5.5f}, {31.5f, 5.5f, 5.5f});
    CHECK(hit.hit);
    CHECK(hit.position.x == doctest::Approx(20.0f));
    CHECK(hit.fraction == doctest::Approx(18.5f / 30.0f));
    hit = volume.raycast({1.5f, 5.5f, 5.5f}, {19.5f, 30.5f, 1.5f});
    CHECK_FALSE(hit.hit);
    CHECK(hit.fraction == 1.0f);
    CHECK(hit.position == glm::vec3(19.5f, 30.5f, 1.5f));
    CHECK(volume.raycast({20.5f, 5.5f, 5.5f}, {25.5f, 5.5f, 5.5f}).fraction == 0.0f); // Starts in it
    // Through the edge of the beam at x = 10, y = 10, from both sides
    CHECK(volume.raycast({9.5f, 11.5f, 5.5f}, {11.5f, 9.5f, 5.5f}).hit);
    CHECK(volume.raycast({8.5f, 11.5f, 5.5f}, {11.5f, 8.5f, 5.5f}).hit);
    CHECK_FALSE(volume.raycast({9.4f, 9.4f, 5.5f}, {9.4f, 11.6f, 5.5f}).hit);
    // Out of the box
    CHECK(volume.raycast({5.0f, 5.0f, 5.0f}, {5.0f, 5.0f, 40.0f}).position.z == doctest::Approx(32.0f));
}

TEST_CASE("NavVolume: changes are the same as a new volume") {
    const glm::ivec3 size(50, 34, 40);
    Pcg32 rng(9);
    std::vector<char> cells(static_cast<std::size_t>(size.x * size.y * size.z), 0);
    const auto cellAt = [&](const glm::ivec3& c) -> char& {
        return cells[static_cast<std::size_t>((c.z * size.y + c.y) * size.x + c.x)];
    };
    const Solid solid = [&](const glm::ivec3& c) { return cellAt(c) != 0; };
    NavVolumeSettings settings;
    settings.agentRadius = 1.2f;
    NavVolume volume(size, solid, settings);
    for (int round = 0; round < 4; round++) {
        for (int i = 0; i < 30; i++) {
            const glm::ivec3 c(static_cast<int>(rng.nextBounded(50)), static_cast<int>(rng.nextBounded(34)),
                               static_cast<int>(rng.nextBounded(40)));
            cellAt(c) = rng.nextFloat01() < 0.8f ? 1 : 0;
            volume.setSolid(c, solid(c));
        }
        volume.setSolid({-1, 0, 0}, false);
        volume.setSolid({0, 34, 0}, false);
        volume.update();
        const NavVolume fresh(size, solid, settings);
        int different = 0;
        for (int z = 0; z < size.z; z++) {
            for (int y = 0; y < size.y; y++) {
                for (int x = 0; x < size.x; x++) {
                    const glm::vec3 centre = glm::vec3(x, y, z) + 0.5f;
                    different += volume.isFree(centre) != fresh.isFree(centre) ? 1 : 0;
                    different += volume.isSolid({x, y, z}) != fresh.isSolid({x, y, z}) ? 1 : 0;
                }
            }
        }
        CHECK(different == 0);
        CHECK(volume.findPath({1, 1, 1}, {48, 32, 38}).points ==
              fresh.findPath({1, 1, 1}, {48, 32, 38}).points);
    }
}

TEST_CASE("NavVolume: from triangles") {
    // A square plate across the box at x = 8.3, with a triangular half missing
    const std::vector<glm::vec3> positions = {{8.3f, 0.0f, 0.0f}, {8.3f, 16.0f, 0.0f}, {8.3f, 0.0f, 16.0f}};
    const std::vector<std::uint32_t> indices = {0, 1, 2, 0, 1, 99};
    const NavVolume volume = NavVolume::fromTriangles({16, 16, 16}, positions, indices);
    int solid = 0;
    for (int z = 0; z < 16; z++) {
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                if (!volume.isSolid({x, y, z})) continue;
                solid++;
                CHECK(x == 8);
                CHECK(y + z <= 16);
            }
        }
    }
    CHECK(solid >= 16 * 17 / 2);
    CHECK(solid <= 16 * 17 / 2 + 15);
    const NavPath path = volume.findPath({2.0f, 2.0f, 2.0f}, {14.0f, 2.0f, 2.0f});
    REQUIRE(path.found());
    CHECK(isClear(volume, path));
    CHECK(path.length() > 16.0f);

    // A sloped one, in larger cells: exactly the cells that points of it are in
    NavVolumeSettings settings;
    settings.cellSize = 2.0f;
    settings.origin = {-4.0f, -4.0f, -4.0f};
    const glm::vec3 a(-3.1f, 0.3f, 1.2f);
    const glm::vec3 b(11.7f, 9.2f, 3.4f);
    const glm::vec3 c(2.6f, 1.9f, 12.8f);
    const NavVolume slope = NavVolume::fromTriangles({10, 10, 10}, {a, b, c}, {0, 1, 2}, settings);
    std::vector<char> seen(1000, 0);
    constexpr int kSteps = 400;
    for (int i = 0; i <= kSteps; i++) {
        for (int j = 0; i + j <= kSteps; j++) {
            const glm::vec3 point =
                a + (b - a) * (static_cast<float>(i) / kSteps) + (c - a) * (static_cast<float>(j) / kSteps);
            const glm::ivec3 cell = slope.cellAt(point);
            seen[static_cast<std::size_t>(cell.z * 100 + cell.y * 10 + cell.x)] = 1;
        }
    }
    int touched = 0;
    int missed = 0;
    for (int i = 0; i < 1000; i++) {
        const bool isSolid = slope.isSolid({i % 10, i / 10 % 10, i / 100});
        touched += isSolid ? 1 : 0;
        missed += seen[static_cast<std::size_t>(i)] != 0 && !isSolid ? 1 : 0;
    }
    CHECK(missed == 0);
    CHECK(touched <= static_cast<int>(std::count(seen.begin(), seen.end(), 1)) + 2);
}

TEST_CASE("NavVolume: searches on several threads") {
    const glm::ivec3 size(64, 64, 64);
    const auto volume = std::make_shared<const NavVolume>(size, boxes(size, 120, 5));
    JobSystem jobs(3);
    std::vector<std::future<NavPath>> paths;
    for (int i = 0; i < 12; i++) {
        paths.push_back(findVolumePathAsync(jobs, volume, {1.5f, 1.5f + static_cast<float>(i * 5), 1.5f},
                                            {62.5f, 60.5f - static_cast<float>(i * 5), 62.5f}));
    }
    for (int i = 0; i < 12; i++) {
        const NavPath alone = volume->findPath({1.5f, 1.5f + static_cast<float>(i * 5), 1.5f},
                                               {62.5f, 60.5f - static_cast<float>(i * 5), 62.5f});
        CHECK(paths[static_cast<std::size_t>(i)].get().points == alone.points);
    }
}
