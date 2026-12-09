#include <doctest/doctest.h>
#include <mge/core/nav/GridPath.h>

#include <cmath>
#include <string>
#include <vector>

using namespace mge;

namespace {
    GridPathOptions orthogonalOnly() {
        GridPathOptions o;
        o.allowDiagonal = false;
        return o;
    }
    GridPathOptions withCornerCutting() {
        GridPathOptions o;
        o.cutCorners = true;
        return o;
    }
    GridPathOptions withMaxExpanded(int n) {
        GridPathOptions o;
        o.maxExpanded = n;
        return o;
    }

    // Map from rows of text: '#' blocked, '~' mud (cost 5), anything else normal ground (cost 1).
    // Row 0 is y = 0.
    struct TextGrid {
        std::vector<std::string> rows;
        glm::ivec2 size() const { return {static_cast<int>(rows[0].size()), static_cast<int>(rows.size())}; }
        GridCost cost() const {
            return [this](int x, int y) {
                const char c = rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
                if (c == '#') return 0.0f;
                if (c == '~') return 5.0f;
                return 1.0f;
            };
        }
    };

    // Total cost of a path, checking every step is to a neighbour
    float pathCost(const std::vector<glm::ivec2>& path, const GridCost& cost) {
        float total = 0.0f;
        for (std::size_t i = 1; i < path.size(); ++i) {
            const glm::ivec2 d = path[i] - path[i - 1];
            REQUIRE(std::abs(d.x) <= 1);
            REQUIRE(std::abs(d.y) <= 1);
            REQUIRE((d.x != 0 || d.y != 0));
            const float step = (d.x != 0 && d.y != 0) ? std::sqrt(2.0f) : 1.0f;
            total += step * cost(path[i].x, path[i].y);
        }
        return total;
    }
}

TEST_CASE("GridPath: straight line and start == goal") {
    const TextGrid g{{"......"}};
    const auto path = findGridPath(g.size(), {0, 0}, {5, 0}, g.cost());
    REQUIRE(path.size() == 6);
    CHECK(path.front() == glm::ivec2(0, 0));
    CHECK(path.back() == glm::ivec2(5, 0));
    CHECK(findGridPath(g.size(), {2, 0}, {2, 0}, g.cost()) == std::vector<glm::ivec2>{{2, 0}});
}

TEST_CASE("GridPath: goes around a wall") {
    const TextGrid g{{
        ".....",
        ".###.",
        ".....",
    }};
    const auto path = findGridPath(g.size(), {2, 0}, {2, 2}, g.cost(), orthogonalOnly());
    REQUIRE_FALSE(path.empty());
    for (const auto& p : path) CHECK(g.cost()(p.x, p.y) > 0.0f);
    CHECK(pathCost(path, g.cost()) == doctest::Approx(6.0f)); // Two across, two down, two back
}

TEST_CASE("GridPath: no path, blocked or outside end points give an empty path") {
    const TextGrid g{{
        "..#..",
        "..#..",
        "..#..",
    }};
    CHECK(findGridPath(g.size(), {0, 0}, {4, 0}, g.cost()).empty());
    CHECK(findGridPath(g.size(), {0, 0}, {2, 1}, g.cost()).empty());  // Goal is a wall
    CHECK(findGridPath(g.size(), {0, 0}, {9, 0}, g.cost()).empty());  // Outside
    CHECK(findGridPath(g.size(), {-1, 0}, {1, 0}, g.cost()).empty()); // Outside
}

TEST_CASE("GridPath: diagonal on and off give the expected lengths") {
    const TextGrid g{{"....", "....", "....", "...."}};
    const auto diag = findGridPath(g.size(), {0, 0}, {3, 3}, g.cost());
    CHECK(diag.size() == 4);
    CHECK(pathCost(diag, g.cost()) == doctest::Approx(3.0f * std::sqrt(2.0f)));
    const auto ortho = findGridPath(g.size(), {0, 0}, {3, 3}, g.cost(), orthogonalOnly());
    CHECK(ortho.size() == 7);
    CHECK(pathCost(ortho, g.cost()) == doctest::Approx(6.0f));
}

TEST_CASE("GridPath: no corner cutting unless allowed, never between two walls") {
    const TextGrid g{{
        ".#",
        "..",
    }};
    // (0,0) → (1,1): the diagonal passes the wall at (1,0); without cutCorners it goes round via (0,1)
    const auto noCut = findGridPath(g.size(), {0, 0}, {1, 1}, g.cost());
    CHECK(noCut.size() == 3);
    const auto cut = findGridPath(g.size(), {0, 0}, {1, 1}, g.cost(), withCornerCutting());
    CHECK(cut.size() == 2);

    const TextGrid squeeze{{
        ".#",
        "#.",
    }};
    CHECK(findGridPath(squeeze.size(), {0, 0}, {1, 1}, squeeze.cost(), withCornerCutting()).empty());
}

TEST_CASE("GridPath: avoids mud when a cheaper detour exists") {
    const TextGrid g{{
        ".......",
        "...~...",
        ".......",
    }};
    const auto path = findGridPath(g.size(), {0, 1}, {6, 1}, g.cost(), orthogonalOnly());
    REQUIRE_FALSE(path.empty());
    for (const auto& p : path) CHECK_FALSE((p.x == 3 && p.y == 1));
    CHECK(pathCost(path, g.cost()) == doctest::Approx(8.0f)); // 6 + up + down beats 5 through the mud
}

TEST_CASE("GridPath: deterministic, and maxExpanded gives up") {
    const TextGrid g{{"........", "........", "........", "........"}};
    const auto a = findGridPath(g.size(), {0, 0}, {7, 3}, g.cost());
    const auto b = findGridPath(g.size(), {0, 0}, {7, 3}, g.cost());
    CHECK(a == b);
    CHECK(findGridPath(g.size(), {0, 0}, {7, 3}, g.cost(), withMaxExpanded(2)).empty());
}
