#include <doctest/doctest.h>

#include <mge/core/Jobs.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Scene.h>
#include <mge/gameplay/FogOfWar.h>
#include <mge/gameplay/GameplayReflection.h>
#include <mge/gameplay/GroupOrders.h>
#include <mge/gameplay/Selection.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace mge;

namespace {
    // Rows of characters: '#' is a wall
    FogOfWar fogOf(const std::vector<std::string>& rows) {
        FogOfWar fog({static_cast<int>(rows[0].size()), static_cast<int>(rows.size())});
        for (int y = 0; y < fog.size().y; ++y) {
            for (int x = 0; x < fog.size().x; ++x) {
                if (rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == '#') {
                    fog.setHeight({x, y}, FogOfWar::kWall);
                }
            }
        }
        return fog;
    }
    // '*' visible, '+' explored, '.' hidden
    std::vector<std::string> picture(const FogOfWar& fog, int team = 0) {
        std::vector<std::string> rows;
        for (int y = 0; y < fog.size().y; ++y) {
            rows.emplace_back();
            for (int x = 0; x < fog.size().x; ++x) {
                rows.back() += ".+*"[static_cast<int>(fog.state({x, y}, team))];
            }
        }
        return rows;
    }
    using Rows = std::vector<std::string>;

    struct Field {
        Registry registry;
        GroupOrders orders;
        std::vector<Entity> units;
        std::vector<std::string> rows;

        explicit Field(std::vector<std::string> map, NavGridMapping mapping = {}) : rows(std::move(map)) {
            std::vector<float> costs;
            for (const std::string& row : rows) {
                for (const char c : row) {
                    costs.push_back(c == '#' ? 0.0f : c == '~' ? 5.0f : 1.0f);
                }
            }
            orders.setMap({static_cast<int>(rows[0].size()), static_cast<int>(rows.size())}, costs, mapping);
        }
        Entity unit(float x, float z, float speed = 4.0f) {
            const Entity entity = registry.create();
            registry.add<Transform>(entity).position = {x, 2.0f, z};
            registry.add<NavAgent>(entity).maxSpeed = speed;
            units.push_back(entity);
            return entity;
        }
        glm::vec2 at(Entity entity) {
            const glm::vec3 p = registry.get<Transform>(entity).position;
            return {p.x, p.z};
        }
        bool moving() {
            return std::any_of(units.begin(), units.end(),
                               [&](Entity e) { return registry.get<UnitOrders>(e).moving(); });
        }
        // Steps until nobody moves. Returns the seconds it took, or -1. Nobody may be in a wall
        float run(float most = 60.0f, JobSystem* jobs = nullptr) {
            bool good = true;
            for (int i = 0; static_cast<float>(i) / 60.0f < most; ++i) {
                if (!moving()) {
                    CHECK(good);
                    return static_cast<float>(i) / 60.0f;
                }
                orders.step(registry, 1.0f / 60.0f, jobs);
                for (const Entity e : units) {
                    good &= orders.cost(glm::ivec2(glm::floor((at(e) - orders.mapping().origin) /
                                                              orders.mapping().cellSize))) > 0.0f;
                }
            }
            CHECK(good);
            return -1.0f;
        }
    };
    std::vector<std::string> open(int width, int height) {
        return std::vector<std::string>(static_cast<std::size_t>(height),
                                        std::string(static_cast<std::size_t>(width), '.'));
    }
} // namespace

TEST_CASE("FogOfWar: walls hide what is behind them, and what was seen stays explored") {
    FogOfWar fog = fogOf({"........", "...##...", "........", "........"});
    CHECK(fog.size() == glm::ivec2(8, 4));
    fog.look(1, {3, 3}, {3.0f, 0});
    CHECK(picture(fog) == Rows{"........", ".*****..", ".*****..", "*******."});
    fog.look(1, {7, 0}, {1.0f, 0});
    CHECK(picture(fog) == Rows{"......**", ".+++++.*", ".+++++..", "+++++++."});
    CHECK(fog.state({6, 0}, 1) == FogState::Hidden); // The other team
    CHECK(fog.state({-1, 0}, 0) == FogState::Hidden);
    CHECK(fog.state({0, 0}, 8) == FogState::Hidden);

    // Two that see the same cell: it stays visible until the last one leaves
    fog.look(2, {7, 0}, {1.0f, 0});
    fog.forget(1);
    fog.forget(1);
    CHECK(fog.visible({6, 0}, 0));
    const std::uint64_t before = fog.revision();
    fog.look(2, {7, 0}, {1.0f, 0}); // Nothing new
    CHECK(fog.revision() == before);
    fog.forget(2);
    CHECK(fog.revision() != before);
    CHECK(fog.state({6, 0}, 0) == FogState::Explored);

    // A radius of 0 is its own cell; outside of the map, or without a team, it sees nothing
    fog.reset({3, 3});
    fog.look(1, {1, 1}, {0.0f, 0});
    fog.look(2, {-1, 1}, {5.0f, 0});
    fog.look(3, {0, 0}, {5.0f, 9});
    fog.look(4, {0, 0}, {-1.0f, 0});
    CHECK(picture(fog) == Rows{"...", ".*.", "..."});
    fog.look(1, {1, 1}, {1e9f, 0});
    CHECK(picture(fog) == Rows{"***", "***", "***"});
}

TEST_CASE("FogOfWar: the walls of a corridor, and what caches look at") {
    FogOfWar fog = fogOf({"#########", ".........", "#########", "........."});
    fog.look(1, {0, 1}, {9.0f, 0});
    CHECK(picture(fog) == Rows{"*********", "*********", "*********", "........."});
    fog.look(1, {0, 1}, {9.0f, 3}); // It changes sides
    CHECK(picture(fog) == Rows{"+++++++++", "+++++++++", "+++++++++", "........."});
    CHECK(fog.visible({4, 1}, 3));

    const auto changes = [&](const std::function<void()>& what) {
        const std::uint64_t before = fog.revision();
        what();
        return fog.revision() != before;
    };
    CHECK(changes([&] { fog.shareSight(3, 0); }));
    CHECK_FALSE(changes([&] { fog.shareSight(3, 0); }));
    CHECK(changes([&] { fog.explore({4, 3}, 0); }));
    CHECK_FALSE(changes([&] { fog.explore({4, 3}, 0); }));
    const json::Value saved = fog.save();
    CHECK(changes([&] { CHECK(fog.load(saved)); }));
    FogPicture seen;
    seen.update(fog, 0, 0.0f);
    CHECK(changes([&] { fog.look(5, {0, 3}, {2.0f, 6}); }));
    CHECK_FALSE(seen.update(fog, 0, 0.0f)); // Another team's business
    const std::uint64_t before = fog.revision();
    fog.reset({9, 4});
    CHECK(fog.revision() > before); // It never goes back
}

TEST_CASE("FogOfWar: heights") {
    FogOfWar fog({7, 1});
    fog.setHeight({3, 0}, 2.0f);
    fog.look(1, {1, 0}, {9.0f, 0});
    CHECK(picture(fog) == Rows{"****..."}); // The hill, but not what is behind
    fog.look(1, {1, 0}, {9.0f, 0, 2.0f});   // From a tower as high as it
    CHECK(picture(fog) == Rows{"*******"});
    fog.look(1, {3, 0}, {2.0f, 0}); // From the hill
    CHECK(picture(fog) == Rows{"+*****+"});
    fog.setHeight({4, 0}, 1.5f);
    fog.look(1, {3, 0}, {3.0f, 0}); // Over a lower one
    CHECK(fog.visible({6, 0}, 0));
    fog.setHeight({4, 0}, 2.5f);
    CHECK_FALSE(fog.visible({6, 0}, 0));
    fog.look(1, {3, 0}, {3.0f, 0, 1.0f}); // Its eyes are over its ground
    CHECK(fog.visible({6, 0}, 0));
    fog.setHeight({4, 0}, 0.0f);
    CHECK(fog.height({3, 0}) == 2.0f);
    CHECK(fog.height({9, 0}) == 0.0f);

    // Something is built, and torn down: at once
    fog.look(1, {0, 0}, {9.0f, 0, 5.0f});
    fog.setHeight({2, 0}, FogOfWar::kWall);
    CHECK(picture(fog) == Rows{"***++++"});
    fog.setHeight({2, 0}, 0.0f);
    CHECK(picture(fog) == Rows{"*******"});
    fog.setHeight({2, 0}, std::nanf(""));
    fog.setHeight({2, 7}, 1.0f);
    CHECK(fog.height({2, 0}) == 0.0f);
    fog.setHeight({2, 0}, FogOfWar::kWall);
    fog.look(1, {0, 0}, {9.0f, 0, FogOfWar::kWall}); // It flies
    CHECK(picture(fog) == Rows{"*******"});
}

TEST_CASE("FogOfWar: sight is symmetric, and moving is the same as starting there") {
    constexpr int kSize = 24;
    Pcg32 rng(517);
    FogOfWar fog({kSize, kSize});
    std::vector<glm::ivec2> free;
    for (int i = 0; i < kSize * kSize; ++i) {
        const glm::ivec2 cell(i % kSize, i / kSize);
        if (rng.nextFloat01() < 0.25f) {
            fog.setHeight(cell, FogOfWar::kWall);
        } else {
            free.push_back(cell);
        }
    }
    FogOfWar walls = fog;
    int pairs = 0, wrong = 0;
    for (int i = 0; i < 60; ++i) {
        const glm::ivec2 a = free[rng.nextU32() % free.size()];
        fog.look(0, a, {9.5f, 0});
        for (const glm::ivec2 b : free) {
            fog.look(1, b, {9.5f, 1});
            pairs += fog.visible(b, 0) ? 1 : 0;
            wrong += fog.visible(b, 0) != fog.visible(a, 1) ? 1 : 0;
            const glm::vec2 away(a - b);
            wrong += fog.visible(b, 0) && glm::length(away) > 9.5f ? 1 : 0;
        }
    }
    CHECK(pairs > 2000);
    CHECK(wrong == 0);
    // Many walks, with walls that come and go: the same as looking once
    for (int i = 0; i < 400; ++i) {
        const auto who = static_cast<std::uint32_t>(rng.nextU32() % 5);
        fog.look(who, free[rng.nextU32() % free.size()], {static_cast<float>(rng.nextU32() % 9), 0});
        if (i % 10 == 0) {
            const glm::ivec2 cell = free[rng.nextU32() % free.size()];
            const float height = i % 20 == 0 ? FogOfWar::kWall : 0.0f;
            fog.setHeight(cell, height);
            walls.setHeight(cell, height);
        }
    }
    std::vector<glm::ivec2> last(5);
    for (std::uint32_t who = 0; who < 5; ++who) {
        last[who] = free[rng.nextU32() % free.size()];
        fog.look(who, last[who], {7.0f, 0});
        walls.look(who, last[who], {7.0f, 0});
    }
    bool same = true;
    for (int i = 0; i < kSize * kSize; ++i) {
        const glm::ivec2 cell(i % kSize, i / kSize);
        same &= fog.visible(cell, 0) == walls.visible(cell, 0);
    }
    CHECK(same);
    for (std::uint32_t who = 0; who < 5; ++who) {
        fog.forget(who);
    }
    for (const std::string& row : picture(fog)) {
        CHECK(row.find('*') == std::string::npos);
    }
}

TEST_CASE("FogOfWar: entities, allies, saving") {
    World world;
    Registry& registry = world.registry();
    FogOfWar fog({6, 2});
    addFogSystem(world, fog, {{-2.0f, 0.0f}, 2.0f});
    const Entity scout = registry.create();
    registry.add<Transform>(scout).position = {-1.0f, 5.0f, 1.0f};
    registry.add<FogViewer>(scout) = {1.0f, 2, 0.0f};
    const Entity nobody = registry.create();
    registry.add<Transform>(nobody);
    registry.add<FogViewer>(nobody) = {1.0f, -1, 0.0f};
    fog.look(0, {5, 0}, {0.0f, 2});        // The same number as an entity's
    const Entity lost = registry.create(); // Not on the map
    registry.add<Transform>(lost).position = {-1e30f, 0.0f, 1.0f};
    registry.add<FogViewer>(lost) = {1.0f, 2, 0.0f};
    world.run(SystemPhase::Fixed, 0.1f);
    CHECK(picture(fog, 2) == Rows{"**...*", "*....."});
    registry.get<Transform>(scout).position.x = 3.5f;
    world.run(SystemPhase::Fixed, 0.1f);
    CHECK(picture(fog, 2) == Rows{"+***.*", "+.*..."});

    fog.shareSight(2, 0);
    CHECK(fog.visible({2, 1}, 0));
    fog.shareSight(0, 1); // It isn't passed on
    CHECK_FALSE(fog.visible({2, 1}, 1));
    fog.look(7, {0, 1}, {0.0f, 0});
    CHECK_FALSE(fog.visible({0, 1}, 2)); // Nor the other way round
    fog.shareSight(2, 0, false);
    CHECK(picture(fog, 0) == Rows{"......", "*....."});
    fog.shareSight(0, 0, false);
    CHECK(fog.visible({0, 1}, 0));

    const json::Value saved = fog.save();
    registry.destroy(scout);
    world.run(SystemPhase::Fixed, 0.1f);
    CHECK(picture(fog, 2) == Rows{"++++.*", "+.+..."});

    FogOfWar later({6, 2});
    later.look(1, {4, 1}, {0.0f, 2});
    CHECK(later.load(saved));
    CHECK(picture(later, 2) == Rows{"++++.+", "+.+.*."});
    CHECK(picture(later, 0) == Rows{"......", "+....."});
    CHECK(json::write(later.save()) != json::write(saved));
    // What isn't a save of this map changes nothing
    const auto parsed = [](const char* text) { return *json::parse(text).value; };
    CHECK_FALSE(FogOfWar({6, 3}).load(saved));
    CHECK_FALSE(later.load(parsed("{}")));
    CHECK_FALSE(later.load(parsed(R"({"size": [6, 2]})")));
    CHECK_FALSE(later.load(parsed(R"({"size": [6, 2], "teams": [{"team": 8, "explored": [0, 1]}]})")));
    CHECK_FALSE(later.load(parsed(R"({"size": [6, 2], "teams": [{"team": 1, "explored": [0, 13]}]})")));
    CHECK_FALSE(later.load(parsed(R"({"size": [6, 2], "teams": [{"team": 1, "explored": [2, -1]}]})")));
    CHECK(picture(later, 1) == Rows{"......", "......"});
    CHECK(later.load(parsed(R"({"size": [6, 2], "teams": [{"team": 1, "explored": [1, 2]}]})")));
    CHECK(picture(later, 1) == Rows{".++...", "......"});
    CHECK(picture(later, 2) == Rows{"......", "....*."}); // What it sees now

    later.explore({0, 0}, 1);
    later.explore({9, 0}, 1);
    CHECK(picture(later, 1) == Rows{"+++...", "......"});
    later.exploreAll(3);
    later.exploreAll(9);
    CHECK(picture(later, 3) == Rows{"++++++", "++++++"});
}

TEST_CASE("FogPicture: fades") {
    FogOfWar fog({3, 1});
    fog.look(1, {0, 0}, {0.0f, 0});
    FogPicture fading;
    CHECK(fading.update(fog, 0, 0.0f)); // The first time it is there at once
    const auto alpha = [&](std::size_t cell) { return static_cast<int>(fading.pixels()[cell * 4 + 3]); };
    CHECK(fading.pixels().size() == 12);
    CHECK(fading.pixels()[0] == 0);
    CHECK(alpha(0) == 0);
    CHECK(alpha(1) == 255);
    CHECK_FALSE(fading.update(fog, 0, 0.1f));
    fog.look(1, {1, 0}, {0.0f, 0});
    CHECK(fading.update(fog, 0, 0.125f));
    CHECK(alpha(0) == 128);
    CHECK(alpha(1) == 128);
    CHECK(alpha(2) == 255);
    CHECK(fading.update(fog, 0, 0.125f));
    CHECK(alpha(0) == 140); // 0.55
    CHECK(alpha(1) == 0);
    CHECK_FALSE(fading.update(fog, 0, 0.125f));
    CHECK(fading.update(fog, 1, 0.0f)); // Another team
    CHECK(alpha(1) == 255);
    fading.fadeSeconds = 0.0f;
    fog.look(2, {2, 0}, {0.0f, 1});
    CHECK(fading.update(fog, 1, 0.0f));
    CHECK(alpha(2) == 0);
}

TEST_CASE("Selection: on the screen") {
    Registry registry;
    const auto add = [&](glm::vec3 position, Selectable selectable) {
        const Entity entity = registry.create();
        registry.add<Transform>(entity).position = position;
        registry.add<Selectable>(entity) = selectable;
        return entity;
    };
    // From above, looking down: 100 pixels per unit, x to the right and z down
    const glm::mat4 projection = glm::orthoRH_ZO(-4.0f, 4.0f, -3.0f, 3.0f, 0.1f, 100.0f);
    const glm::mat4 looking = glm::lookAt(glm::vec3(0, 50, 0), glm::vec3(0), glm::vec3(0, 0, -1));
    const ScreenView view(projection * looking, {800.0f, 600.0f});
    const auto spot = view.project({1.0f, 0.0f, 2.0f}, 0.5f);
    REQUIRE(spot);
    CHECK(spot->centre.x == doctest::Approx(500.0f));
    CHECK(spot->centre.y == doctest::Approx(500.0f));
    CHECK(spot->radius == doctest::Approx(50.0f));

    const Entity a = add({-2, 0, 0}, {0.5f, 0, 1, 1});
    const Entity b = add({0, 0, 0}, {0.5f, 0, 2, 1});
    const Entity above = add({0.4f, 5, 0}, {0.5f, 0, 1, 1});
    const Entity base = add({2, 0, 0}, {1.0f, 0, 3, 0});
    const Entity enemy = add({0, 0, 2}, {0.5f, 1, 1, 1});
    const Entity outside = add({20, 0, 0}, {0.5f, 0, 1, 1});

    CHECK(entityAt(registry, view, {200, 300}) == a);
    CHECK(entityAt(registry, view, {370, 300}) == b);
    CHECK(entityAt(registry, view, {420, 300}) == above); // Both contain it: the closer one
    CHECK(entityAt(registry, view, {200, 353}) == a);     // A bit beside
    CHECK(entityAt(registry, view, {200, 355}).isNull());
    CHECK(entityAt(registry, view, {348, 300}) == b); // Two pixels from it
    CHECK(entityAt(registry, view, {400, 500}) == enemy);
    {
        // Under the pointer is better than closer to it, whichever comes first
        Registry two;
        for (const float x : {0.0f, 1.0f, 5.0f, 4.0f}) {
            const Entity entity = two.create();
            two.add<Transform>(entity).position = {x * 0.5f, 0.0f, 0.0f};
            two.add<Selectable>(entity).radius = static_cast<int>(x) % 4 == 0 ? 0.249f : 0.251f;
        }
        const ScreenView wide(projection * looking, {800.0f, 600.0f});
        const Entity first = entityAt(two, wide, {425, 300}), second = entityAt(two, wide, {625, 300});
        CHECK(two.get<Transform>(first).position.x == 0.5f);
        CHECK(two.get<Transform>(second).position.x == 2.5f);
    }
    CHECK(entityAt(registry, view, {400, 500}, [&](Entity e, const Selectable&) {
              return e != enemy;
          }).isNull());
    CHECK(entitiesInBox(registry, view, {260, 310}, {240, 290}) == std::vector<Entity>{a}); // Touches it
    CHECK(entitiesInBox(registry, view, {260, 310}, {251, 290}).empty());
    CHECK(entitiesInBox(registry, view, {239, 340}, {250, 360}).empty()); // Only its bounding box

    Selection selection;
    selection.click(registry, view, {200, 300});
    CHECK(selection.entities(registry) == std::vector<Entity>{a});
    CHECK(registry.get<Selectable>(a).selected);
    selection.click(registry, view, {370, 300}, SelectMode::Add);
    selection.click(registry, view, {370, 300}, SelectMode::Add);
    CHECK(selection.entities(registry) == std::vector<Entity>{a, b});
    selection.click(registry, view, {200, 300}, SelectMode::Toggle);
    CHECK(selection.entities(registry) == std::vector<Entity>{b});
    CHECK_FALSE(registry.get<Selectable>(a).selected);
    selection.click(registry, view, {10, 10}, SelectMode::Add);
    CHECK(selection.entities(registry).size() == 1);
    selection.click(registry, view, {400, 500}); // Not of the team: like the ground
    CHECK(selection.entities(registry).empty());
    CHECK_FALSE(registry.get<Selectable>(b).selected);

    // Units before buildings
    selection.box(registry, view, {0, 0}, {800, 600});
    CHECK(selection.entities(registry) == std::vector<Entity>{a, b, above});
    selection.box(registry, view, {550, 100}, {800, 600});
    CHECK(selection.entities(registry) == std::vector<Entity>{base});
    selection.team = -1;
    selection.box(registry, view, {0, 0}, {800, 600});
    CHECK(selection.entities(registry).size() == 4);
    selection.team = 0;
    selection.filter = [&](Entity e, const Selectable&) { return e != b; };
    selection.box(registry, view, {0, 0}, {800, 600});
    CHECK(selection.entities(registry) == std::vector<Entity>{a, above});
    selection.filter = {};

    selection.kindAt(registry, view, {200, 300});
    CHECK(selection.entities(registry) == std::vector<Entity>{a, above}); // Not the one outside
    // With Toggle, the first of the two clicks took it out
    selection.click(registry, view, {200, 300}, SelectMode::Toggle);
    selection.kindAt(registry, view, {200, 300}, SelectMode::Toggle);
    CHECK(selection.entities(registry) == std::vector<Entity>{above, a});
    selection.kindAt(registry, view, {10, 10});
    CHECK(selection.entities(registry).empty());

    // Groups
    selection.select(registry, {b, outside, enemy, kNullEntity});
    CHECK(selection.entities(registry) == std::vector<Entity>{b, outside});
    selection.store(registry, 3);
    selection.store(registry, 10);
    selection.clear(registry);
    CHECK_FALSE(selection.recall(registry, 2));
    CHECK_FALSE(selection.recall(registry, -1));
    CHECK(selection.recall(registry, 3));
    CHECK(selection.entities(registry) == std::vector<Entity>{b, outside});
    selection.select(registry, selection.entities(registry)); // The list itself
    CHECK(selection.entities(registry).size() == 2);
    registry.destroy(b);
    CHECK(selection.entities(registry) == std::vector<Entity>{outside});
    selection.select(registry, {a});
    CHECK(selection.recall(registry, 3, SelectMode::Add));
    CHECK(selection.entities(registry) == std::vector<Entity>{a, outside});
    registry.remove<Selectable>(outside);
    CHECK_FALSE(selection.recall(registry, 3));
    CHECK(selection.entities(registry) == std::vector<Entity>{a});
}

TEST_CASE("Selection: perspective, 2D cameras and gestures") {
    CameraMatrices camera;
    camera.viewProjection = glm::perspectiveRH_ZO(glm::radians(90.0f), 2.0f, 0.1f, 100.0f);
    const ScreenView view(camera, {200.0f, 100.0f});
    const auto spot = view.project({0.0f, 0.0f, -5.0f}, 1.0f);
    REQUIRE(spot);
    CHECK(spot->centre.x == doctest::Approx(100.0f));
    CHECK(spot->centre.y == doctest::Approx(50.0f));
    CHECK(spot->radius == doctest::Approx(10.0f)); // 5 units are half of the height
    CHECK_FALSE(view.project({0.0f, 0.0f, 5.0f}, 1.0f));
    CHECK(glm::distance(view.ray({100, 50}).direction, {0, 0, -1}) < 1e-4f);
    CHECK_FALSE(view.ground({100, 20}, -3.0f)); // The sky
    const auto ground = view.ground({150, 90}, -3.0f);
    REQUIRE(ground);
    CHECK(ground->y == doctest::Approx(-3.0f));
    CHECK(glm::distance(view.project(*ground, 0.0f)->centre, {150, 90}) < 0.01f);

    Camera2D flat;
    flat.position = {30.0f, 40.0f};
    flat.zoom = 2.0f;
    flat.rotation = 0.5f;
    flat.viewport = {640.0f, 360.0f};
    const ScreenView flatView(flat);
    for (const glm::vec2 p : {glm::vec2(30, 40), glm::vec2(0, 0), glm::vec2(77, -12)}) {
        const auto there = flatView.project({p, 3.0f}, 1.5f);
        REQUIRE(there);
        CHECK(glm::distance(there->centre, flat.worldToScreen(p)) < 0.01f);
        CHECK(there->radius == doctest::Approx(3.0f));
    }
    CHECK(flatView.viewport() == flat.viewport);

    using Kind = SelectGesture::Kind;
    SelectGesture gesture;
    CHECK_FALSE(gesture.release({0, 0}, 0.0));
    gesture.press({10, 10});
    CHECK_FALSE(gesture.box());
    gesture.move({13, 10});
    CHECK_FALSE(gesture.box());
    CHECK(gesture.release({13, 10}, 1.0)->kind == Kind::Click);
    gesture.press({13, 11});
    CHECK(gesture.release({13, 11}, 1.3)->kind == Kind::DoubleClick);
    gesture.press({13, 11});
    CHECK(gesture.release({13, 11}, 1.4)->kind == Kind::Click); // Not again
    gesture.press({33, 11});
    CHECK(gesture.release({33, 11}, 1.5)->kind == Kind::Click); // Elsewhere
    gesture.press({33, 11});
    CHECK(gesture.release({33, 11}, 2.0)->kind == Kind::Click); // Late
    gesture.press({50, 60});
    gesture.move({20, 80});
    REQUIRE(gesture.box());
    CHECK((*gesture.box())[0] == glm::vec2(20, 60));
    CHECK((*gesture.box())[1] == glm::vec2(50, 80));
    gesture.move({50, 61}); // Back: still a box
    const auto box = gesture.release({51, 61}, 2.1);
    REQUIRE(box);
    CHECK(box->kind == Kind::Box);
    CHECK(box->from == glm::vec2(50, 60));
    CHECK(box->to == glm::vec2(51, 61));
    CHECK_FALSE(gesture.box());
    gesture.press({51, 61});
    CHECK(gesture.release({51, 61}, 2.2)->kind == Kind::Click); // A box isn't the first of two clicks
    gesture.press({51, 61});
    gesture.release({90, 61}, 2.3);
    gesture.press({51, 61});
    CHECK(gesture.release({51, 61}, 2.4)->kind == Kind::Click);
    gesture.press({1, 1});
    gesture.cancel();
    CHECK_FALSE(gesture.release({1, 1}, 3.0));

    Registry registry;
    const Entity entity = registry.create();
    registry.add<Transform>(entity).position = {0.0f, 0.0f, -5.0f};
    registry.add<Selectable>(entity);
    Selection selection;
    for (const Kind kind : {Kind::Click, Kind::DoubleClick, Kind::Box}) {
        selection.apply(registry, view, {kind, {90, 40}, {100, 50}});
        CHECK(selection.entities(registry).size() == 1);
        selection.clear(registry);
    }
}

TEST_CASE("Formations: places") {
    using V = std::vector<glm::vec2>;
    CHECK(formationOffsets(Formation::Box, 0, 1.0f).empty());
    CHECK(formationOffsets(Formation::Circle, 0, 1.0f).empty());
    CHECK(formationOffsets(Formation::Box, 4, 2.0f) == V{{-1, 1}, {1, 1}, {-1, -1}, {1, -1}});
    CHECK(formationOffsets(Formation::Box, 3, 2.0f) == V{{-1, 1}, {1, 1}, {0, -1}}); // The last row, centred
    CHECK(formationOffsets(Formation::Line, 4, 1.0f) == V{{-1.5f, 0}, {-0.5f, 0}, {0.5f, 0}, {1.5f, 0}});
    CHECK(formationOffsets(Formation::Column, 4, 1.0f) == V{{0, 1.5f}, {0, 0.5f}, {0, -0.5f}, {0, -1.5f}});
    CHECK(formationOffsets(Formation::Wedge, 3, 2.0f) == V{{0, 1}, {-1, -1}, {1, -1}});
    for (const Formation shape :
         {Formation::Box, Formation::Line, Formation::Column, Formation::Wedge, Formation::Circle}) {
        for (const std::size_t count : {std::size_t{1}, std::size_t{2}, std::size_t{7}, std::size_t{40}}) {
            const V all = formationOffsets(shape, count, 1.5f);
            REQUIRE(all.size() == count);
            float closest = 1e9f;
            for (std::size_t i = 0; i < count; ++i) {
                for (std::size_t j = 0; j < i; ++j) {
                    closest = std::min(closest, glm::distance(all[i], all[j]));
                    CHECK(all[i].y <= all[j].y + 1e-4f); // The front first
                }
            }
            if (count > 1) {
                CHECK(closest == doctest::Approx(1.5f));
            }
        }
    }
}

TEST_CASE("GroupOrders: a group goes around a wall and ends in formation") {
    std::vector<std::string> map = open(24, 16);
    for (std::size_t y = 0; y < 13; ++y) {
        map[y][12] = '#';
    }
    Field field(map, {{-12.0f, -8.0f}, 1.0f});
    for (int i = 0; i < 9; ++i) {
        field.unit(-9.0f + static_cast<float>(i % 3) * 0.8f, -5.0f + static_cast<float>(i / 3) * 0.8f,
                   i == 4 ? 3.0f : 5.0f);
    }
    GroupOrders::Options options;
    options.spacing = 1.0f;
    options.facing = glm::vec2(1.0f, 0.0f);
    CHECK(field.orders.move(field.registry, field.units, {7.0f, 0.0f, -4.0f}, options) == 9);
    CHECK(field.orders.fieldCount() == 0);
    const float seconds = field.run();
    CHECK(seconds > 7.0f); // Some 24 units, as fast as the slowest
    CHECK(seconds < 12.0f);
    CHECK(field.orders.fieldCount() == 1);
    for (int i = 0; i < 60; ++i) { // Those that were pushed aside go back
        field.orders.step(field.registry, 1.0f / 60.0f);
    }
    // One in each place
    std::set<std::pair<int, int>> places;
    for (const Entity e : field.units) {
        const glm::vec2 offset = field.at(e) - glm::vec2(7.0f, -4.0f);
        CHECK(glm::distance(offset, glm::round(offset)) < 0.15f);
        places.insert({static_cast<int>(std::round(offset.x)), static_cast<int>(std::round(offset.y))});
        CHECK(field.registry.get<Transform>(e).position.y == 2.0f);
        CHECK(field.registry.get<NavAgent>(e).arrived);
    }
    CHECK(places.size() == 9);
    CHECK(places.count({-1, -1}) + places.count({1, 1}) == 2);
    for (int i = 0; i < 130; ++i) {
        field.orders.step(field.registry, 1.0f / 60.0f);
    }
    CHECK(field.orders.fieldCount() == 0); // Nobody needs it any more
}

TEST_CASE("GroupOrders: who gets which place") {
    Field field(open(20, 20));
    const Entity behindLeft = field.unit(4, 9), behindRight = field.unit(4, 11);
    const Entity frontRight = field.unit(5, 12), frontLeft = field.unit(5, 8);
    field.orders.move(field.registry, {frontRight, behindRight, behindLeft, frontLeft, frontLeft},
                      {15, 0, 10});
    const auto place = [&](Entity e) { return field.registry.get<UnitOrders>(e).moves.back().place; };
    CHECK(place(frontLeft) == glm::vec2(15.375f, 9.625f)); // 2.5 radii apart
    CHECK(place(frontRight) == glm::vec2(15.375f, 10.375f));
    CHECK(place(behindLeft) == glm::vec2(14.625f, 9.625f));
    CHECK(place(behindRight) == glm::vec2(14.625f, 10.375f));

    // One after the other: from where they will be
    GroupOrders::Options after;
    after.queue = true;
    after.keepTogether = false;
    field.orders.move(field.registry, field.units, {15, 0, 3}, after);
    CHECK(field.registry.get<UnitOrders>(frontLeft).moves.size() == 2);
    CHECK(field.registry.get<UnitOrders>(frontLeft).moves[0].pace == 4.0f);
    CHECK(field.registry.get<UnitOrders>(frontLeft).moves[1].pace == 0.0f);
    CHECK(place(frontLeft).y < place(behindRight).y); // It was on the north side
    CHECK(place(frontLeft).x > 15.0f);
    CHECK(field.run() > 0.0f);
    for (const Entity e : field.units) {
        CHECK(glm::distance(field.at(e), glm::vec2(15, 3)) < 0.7f);
    }
    // They cross: the queued order counts from the places of the first ones
    Field two(open(20, 20));
    const Entity north = two.unit(4, 4), south = two.unit(4, 16);
    two.orders.move(two.registry, {north}, {10, 0, 16});
    two.orders.move(two.registry, {south}, {10, 0, 4});
    after.facing = glm::vec2(1, 0);
    after.formation = Formation::Line;
    two.orders.move(two.registry, two.units, {16, 0, 10}, after);
    after.facing = std::nullopt;
    after.formation = Formation::Box;
    CHECK(two.registry.get<UnitOrders>(north).moves[1].place.y >
          two.registry.get<UnitOrders>(south).moves[1].place.y);
    // Without queue, it is instead
    field.orders.move(field.registry, field.units, {15, 0, 15}, after);
    field.orders.move(field.registry, field.units, {5, 0, 15});
    CHECK(field.registry.get<UnitOrders>(frontLeft).moves.size() == 1);

    // Entities that can't move are left out
    const Entity stone = field.registry.create();
    field.registry.add<Transform>(stone);
    CHECK(field.orders.move(field.registry, {stone, kNullEntity}, {5, 0, 5}) == 0);
    CHECK(GroupOrders().move(field.registry, field.units, {5, 0, 5}) == 0);
}

TEST_CASE("GroupOrders: where there is no way, and little room") {
    // Two islands, and a room for one cell each way
    Field field({"..........#....", "..........#....", "..........#....", "########..#....",
                 "#..#......#....", "#.........#....", "#..#......#....", "########..#...."});
    std::vector<Entity> west, east;
    for (int i = 0; i < 6; ++i) {
        west.push_back(field.unit(0.5f + static_cast<float>(i), 1.0f));
    }
    east.push_back(field.unit(13.5f, 7.0f));
    CHECK(field.orders.move(field.registry, field.units, {2.0f, 0.0f, 5.5f}) == 7);
    CHECK(field.run() > 0.0f);
    int inside = 0;
    for (const Entity e : west) {
        inside += field.at(e).x < 3.2f && field.at(e).y > 4.0f ? 1 : 0;
    }
    CHECK(inside == 6);
    CHECK(glm::distance(field.at(east[0]), {11.5f, 5.5f}) < 0.2f); // As close as it can

    // Onto a wall
    CHECK(field.orders.move(field.registry, {west[0]}, {4.5f, 0.0f, 3.2f}) == 1);
    CHECK(field.run() > 0.0f);
    CHECK(glm::distance(field.at(west[0]), {4.5f, 2.5f}) < 0.2f);
    // Too many for the room: they still end
    Field tight({"#####", "#...#", "#...#", "#####"});
    for (int i = 0; i < 40; ++i) {
        tight.unit(1.2f + static_cast<float>(i % 8) * 0.3f, 1.2f + static_cast<float>(i / 8) * 0.3f);
    }
    tight.orders.move(tight.registry, tight.units, {2.5f, 0.0f, 2.0f});
    CHECK(tight.run(20.0f) >= 0.0f);
}

TEST_CASE("GroupOrders: hold, stop, posts and changes of the map") {
    Field field(open(20, 9));
    const Entity a = field.unit(2, 4.5f), b = field.unit(3, 4.5f);
    const auto run = [&](float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) {
            field.orders.step(field.registry, 1.0f / 60.0f);
        }
    };
    field.orders.move(field.registry, field.units, {17, 0, 4.5f});
    run(1.0f);
    field.registry.get<UnitOrders>(a).hold = true;
    run(0.5f);
    const glm::vec2 held = field.at(a);
    run(3.0f);
    CHECK(field.at(a) == held);
    CHECK(field.registry.get<UnitOrders>(a).moving());
    CHECK_FALSE(field.registry.get<UnitOrders>(b).moving());
    field.registry.get<UnitOrders>(a).hold = false;
    // A wall across the way, but for a hole in the corner; and one where it stands
    for (int y = 0; y < 8; ++y) {
        field.orders.setCost({14, y}, 0.0f);
    }
    const glm::ivec2 under(glm::floor(field.at(a)));
    field.orders.setCost(under, 0.0f);
    field.orders.setCost({-1, 0}, 0.0f);
    run(1.0f);
    CHECK(glm::ivec2(glm::floor(field.at(a))) != under);
    field.units = {a};
    CHECK(field.run() > 0.0f);
    CHECK(glm::distance(field.at(a), {17, 4.5f}) < 0.5f);

    // Pushed aside, it comes back
    const glm::vec2 post = field.registry.get<UnitOrders>(a).post;
    field.registry.get<Transform>(a).position.z += 1.0f;
    run(2.0f);
    CHECK(glm::distance(field.at(a), post) < 0.05f);
    // Put elsewhere, it stays there after a stop
    field.registry.get<Transform>(a).position = {2.0f, 0.0f, 2.0f};
    field.orders.stop(field.registry, {a, kNullEntity});
    run(1.0f);
    CHECK(glm::distance(field.at(a), {2, 2}) < 0.05f);
    // The place it goes to gets blocked, or cut off
    field.orders.move(field.registry, {a}, {8, 0, 2.5f});
    field.orders.setCost({8, 2}, 0.0f);
    CHECK(field.run() > 0.0f);
    CHECK(glm::distance(field.at(a), {7.5f, 2.5f}) < 0.2f);
    field.orders.move(field.registry, {a}, {18, 0, 2.5f});
    field.orders.setCost({14, 8}, 0.0f);
    CHECK(field.run() > 0.0f);
    CHECK(glm::distance(field.at(a), {13.5f, 2.5f}) < 0.2f);
    // Out of use
    field.registry.get<NavAgent>(a).active = false;
    field.orders.move(field.registry, {a}, {3, 0, 3});
    const glm::vec2 before = field.at(a);
    run(1.0f);
    CHECK(field.at(a) == before);

    field.orders.setMap({2, 2}, {1.0f}, {}); // Not a map: the one before stays
    field.orders.setMap({1, 1}, {1.0f}, {{0, 0}, 0.0f});
    CHECK(field.orders.size() == glm::ivec2(20, 9));
    CHECK(field.orders.cost({14, 8}) == 0.0f);
    CHECK(field.orders.cost({14, 9}) == 0.0f);
    CHECK(field.orders.cost({13, 8}) == 1.0f);
}

TEST_CASE("GroupOrders: its own way around the goal, also when it gets blocked") {
    std::vector<std::string> map = open(24, 12);
    for (std::size_t y = 2; y < 12; ++y) {
        map[y][10] = '#';
    }
    Field field(map);
    const Entity unit = field.unit(9.5f, 2.9f);
    field.unit(12.5f, 3.5f);
    GroupOrders::Options options{Formation::Line, 10.0f, glm::vec2(0.0f, -1.0f)};
    field.orders.move(field.registry, field.units, {16.5f, 0, 4.5f}, options);
    const auto step = [&](int count) {
        for (int i = 0; i < count; ++i) {
            field.orders.step(field.registry, 1.0f / 60.0f);
        }
    };
    step(5);
    const UnitOrders& orders = field.registry.get<UnitOrders>(unit);
    CHECK(orders.moves[0].place == glm::vec2(11.5f, 4.5f));
    CHECK(orders.route.size() > 1); // Over the top of the wall
    CHECK(field.at(unit).y < 2.9f);
    step(5);
    field.orders.setCost({11, 1}, 0.0f); // Its end is there, and the way on isn't
    field.orders.setCost({11, 0}, 0.0f);
    field.orders.setCost({10, 6}, 1.0f);
    CHECK(field.run() > 0.0f);
    CHECK(glm::distance(field.at(unit), {11.5f, 4.5f}) < 0.1f);
    CHECK(orders.route.empty());
}

TEST_CASE("GroupOrders: five hundred units in a maze, all arrive") {
    constexpr int kSize = 96;
    std::vector<std::string> map = open(kSize, kSize);
    Pcg32 rng(3);
    for (int i = 0; i < kSize * kSize / 8; ++i) {
        map[rng.nextBounded(kSize)][rng.nextBounded(kSize)] = '#';
    }
    Field field(map);
    for (int i = 0; i < 500; ++i) {
        field.unit(2.5f + static_cast<float>(i % 50), 2.5f + static_cast<float>(i / 50), 6.0f);
    }
    for (const Entity e : field.units) { // Out of the walls
        while (field.orders.cost(glm::ivec2(glm::floor(field.at(e)))) <= 0.0f) {
            field.registry.get<Transform>(e).position.x += 1.0f;
        }
    }
    field.orders.move(field.registry, field.units, {60, 0, 60});
    CHECK(field.run(40.0f) > 0.0f);
    int there = 0;
    for (const Entity e : field.units) {
        there += glm::distance(field.at(e), glm::vec2(60, 60)) < 24.0f ? 1 : 0;
    }
    CHECK(there >= 495); // The others were walled in
}

TEST_CASE("GroupOrders: the same with threads, in a world, and after saving") {
    std::vector<std::string> map = open(48, 48);
    Pcg32 rng(9);
    for (int i = 0; i < 300; ++i) {
        map[6 + rng.nextU32() % 36][6 + rng.nextU32() % 36] = i % 3 == 0 ? '~' : '#';
    }
    const auto fill = [](Field& field) {
        for (int i = 0; i < 200; ++i) {
            field.unit(1.0f + static_cast<float>(i % 40), 0.5f + static_cast<float>(i / 40));
        }
        const std::vector<Entity> half(field.units.begin(), field.units.begin() + 100);
        field.orders.move(field.registry, field.units, {24, 0, 45}, {Formation::Line});
        field.orders.move(field.registry, half, {45, 0, 24}, {Formation::Circle});
    };
    Field serial(map), threaded(map);
    fill(serial);
    fill(threaded);
    JobSystem jobs(3);
    CHECK(serial.run() > 0.0f);
    CHECK(threaded.run(60.0f, &jobs) > 0.0f);
    bool same = true;
    for (std::size_t i = 0; i < serial.units.size(); ++i) {
        same &= serial.at(serial.units[i]) == threaded.at(threaded.units[i]);
    }
    CHECK(same);

    // Half way, saved and loaded: they go on
    World world;
    Field field(open(16, 16));
    const Entity e = field.unit(1, 1);
    field.orders.move(field.registry, {e}, {8, 0, 8});
    Reflection reflection;
    registerCoreComponents(reflection);
    registerGameplayComponents(reflection);
    field.registry.add<Selectable>(e) = {0.7f, 1, 2, 3, true};
    field.registry.add<FogViewer>(e) = {5.0f, 1, 2.0f};
    const json::Value scene = saveScene(field.registry, reflection);
    const SceneLoadResult loaded = loadScene(world.registry(), reflection, scene);
    CHECK(loaded.warnings.empty());
    GroupOrders again;
    again.setMap({16, 16}, std::vector<float>(256, 1.0f));
    addGroupOrderSystem(world, again);
    for (int i = 0; i < 300; ++i) {
        world.run(SystemPhase::Fixed, 1.0f / 60.0f);
    }
    int units = 0;
    world.registry().each<UnitOrders, Transform, Selectable, FogViewer>(
        [&](Entity, UnitOrders& orders, Transform& transform, Selectable& selectable, FogViewer& viewer) {
            ++units;
            CHECK_FALSE(orders.moving());
            CHECK(orders.hasPost);
            CHECK(glm::distance(transform.position, {8, 2, 8}) < 0.05f);
            CHECK(selectable.kind == 2);
            CHECK_FALSE(selectable.selected); // Nobody has chosen it
            CHECK(viewer.eyeHeight == 2.0f);
        });
    CHECK(units == 1);
}

TEST_CASE("GroupOrders: an order in the middle of another, and a wall far from the goal") {
    Field field(open(30, 12));
    const Entity slow = field.unit(2.5f, 5.5f, 2.0f), fast = field.unit(2.5f, 6.5f, 6.0f);
    const auto run = [&](float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) {
            field.orders.step(field.registry, 1.0f / 60.0f);
        }
    };
    field.orders.move(field.registry, field.units, {5.5f, 0.0f, 6.0f});
    auto& orders = field.registry.get<UnitOrders>(fast);
    CHECK(orders.moves[0].pace == 2.0f);
    orders.swaps = 3;
    run(1.0f);
    CHECK_FALSE(field.registry.get<NavAgent>(fast).arrived);
    field.orders.move(field.registry, {fast}, {27.5f, 0.0f, 5.5f}); // Farther than it ever was from the first
    CHECK(field.registry.get<UnitOrders>(fast).swaps == 0);
    run(0.5f);
    for (int y = 1; y < 12; ++y) {
        field.orders.setCost({15, y}, 0.0f); // The way it was going
    }
    CHECK(field.run() > 0.0f);
    CHECK(glm::distance(field.at(fast), {27.5f, 5.5f}) < 0.1f);

    // Stopped on its way, it keeps its ground
    field.orders.move(field.registry, {slow}, {12.5f, 0.0f, 5.5f});
    field.registry.get<UnitOrders>(slow).hasPost = false;
    run(1.0f);
    field.orders.stop(field.registry, {slow});
    const glm::vec2 here = field.at(slow);
    field.registry.get<Transform>(slow).position.z += 1.0f;
    run(2.0f);
    CHECK(glm::distance(field.at(slow), here) < 0.05f);
}

TEST_CASE("GroupOrders: nobody goes between two corners, nor to a place far around") {
    // The way from the left to the right half is the hole at the bottom, not the corner in the middle
    Field field({"....#.....", "....#.....", "....#.....", ".....#....", ".....#....", ".....#....",
                 ".....#....", "....#.....", "....#.....", ".........."});
    for (int i = 0; i < 6; ++i) {
        field.unit(1.0f + static_cast<float>(i % 2), 1.0f + static_cast<float>(i / 2));
    }
    // Half of the formation would be behind the wall
    GroupOrders::Options options;
    options.spacing = 1.0f;
    options.facing = glm::vec2(0.0f, 1.0f);
    options.formation = Formation::Line;
    field.orders.move(field.registry, field.units, {3.0f, 0.0f, 1.5f}, options);
    std::vector<glm::vec2> places;
    for (const Entity e : field.units) {
        places.push_back(field.registry.get<UnitOrders>(e).moves[0].place);
        CHECK(places.back().x < 4.0f);
        for (std::size_t i = 0; i + 1 < places.size(); ++i) {
            CHECK(glm::distance(places[i], places.back()) > 0.89f);
        }
    }
    CHECK(field.run() > 0.0f);
    field.orders.move(field.registry, {field.units[0]}, {6.5f, 0.0f, 1.5f});
    float deepest = 0.0f;
    for (int i = 0; i < 1200 && field.registry.get<UnitOrders>(field.units[0]).moving(); ++i) {
        field.orders.step(field.registry, 1.0f / 60.0f);
        deepest = std::max(deepest, field.at(field.units[0]).y);
    }
    CHECK(deepest > 9.0f);
    CHECK(glm::distance(field.at(field.units[0]), {6.5f, 1.5f}) < 0.1f);

    // The place of one is cut off, then the goal of all
    field.orders.move(field.registry, {field.units[0]}, {7.5f, 0.0f, 5.5f});
    UnitOrders& orders = field.registry.get<UnitOrders>(field.units[0]);
    orders.moves[0].place = {8.5f, 5.5f};
    const auto wall = [&](glm::ivec2 around, float cost) {
        for (const glm::ivec2 step : {glm::ivec2(1, 0), {-1, 0}, {0, 1}, {0, -1}}) {
            field.orders.setCost(around + step, cost);
        }
    };
    wall({8, 5}, 0.0f);
    field.orders.setCost({7, 5}, 1.0f);
    field.orders.setCost({7, 4}, 0.0f);
    field.orders.setCost({7, 6}, 0.0f);
    field.orders.setCost({8, 5}, 0.0f);
    field.orders.setCost({7, 4}, 1.0f);
    field.orders.setCost({7, 6}, 1.0f);
    field.orders.step(field.registry, 1.0f / 60.0f);
    CHECK(orders.moves[0].place == orders.moves[0].goal);
    wall({7, 5}, 0.0f);
    orders.moves[0].place = {7.5f, 5.5f};
    field.orders.step(field.registry, 1.0f / 60.0f);
    CHECK(orders.moves[0].goal != glm::vec2(7.5f, 5.5f));
    CHECK(orders.moves[0].place == orders.moves[0].goal);
}

TEST_CASE("GroupOrders: somebody is in the way") {
    enum {
        Friend,
        Holding,
        Stranger
    };
    for (const int who : {Friend, Holding, Stranger}) {
        CAPTURE(who);
        Field field({"##########", "..........", "##########"}); // Only one fits
        const Entity there = field.unit(6.5f, 1.5f), late = field.unit(1.5f, 1.5f);
        field.orders.move(field.registry, {late}, {8.5f, 0.0f, 1.5f});
        UnitOrders& posted = field.registry.add<UnitOrders>(there);
        posted.hasPost = true;
        posted.post = {6.5f, 1.5f};
        posted.lastGoal = who == Stranger ? glm::vec2(6.5f, 1.5f) : glm::vec2(8.5f, 1.5f);
        posted.hold = who == Holding;
        if (who == Holding) {
            field.registry.get<NavAgent>(there).separationStrength = 0.0f; // Nobody pushes it either
        }
        for (int i = 0; i < 400; ++i) {
            field.orders.step(field.registry, 1.0f / 60.0f);
        }
        CHECK_FALSE(field.registry.get<UnitOrders>(late).moving());
        CHECK_FALSE(field.registry.get<UnitOrders>(there).moving());
        if (who == Friend) { // It goes on to the end, and leaves its place
            CHECK(glm::distance(field.at(there), {8.5f, 1.5f}) < 0.1f);
            CHECK(glm::distance(field.at(late), {6.5f, 1.5f}) < 0.1f);
        } else {
            CHECK(field.registry.get<UnitOrders>(there).post == glm::vec2(6.5f, 1.5f));
            CHECK(field.registry.get<UnitOrders>(there).swaps == 0);
        }
        if (who == Stranger) { // It stays where it gave up
            CHECK(field.registry.get<UnitOrders>(late).post.x < 8.0f);
        }
    }
    // One stands on its place, and leaves later
    Field field(open(12, 5));
    const Entity there = field.unit(8.5f, 2.5f), late = field.unit(1.5f, 2.5f);
    field.orders.move(field.registry, {late}, {8.5f, 0.0f, 2.5f});
    UnitOrders& posted = field.registry.add<UnitOrders>(there);
    posted.hasPost = true;
    posted.post = {8.5f, 2.5f};
    for (int i = 0; i < 400; ++i) {
        field.orders.step(field.registry, 1.0f / 60.0f);
    }
    CHECK_FALSE(field.registry.get<UnitOrders>(late).moving());
    CHECK(glm::distance(field.at(late), {8.5f, 2.5f}) > 0.1f);
    field.registry.destroy(there);
    for (int i = 0; i < 100; ++i) {
        field.orders.step(field.registry, 1.0f / 60.0f);
    }
    CHECK(glm::distance(field.at(late), {8.5f, 2.5f}) < 0.05f);
}

TEST_CASE("GroupOrders: corners that touch, and places behind a wall nearby") {
    Field corner({".....", "..#..", ".#...", ".....", "....."});
    const Entity one = corner.unit(1.5f, 1.5f);
    corner.orders.move(corner.registry, {one}, {3.5f, 0.0f, 3.5f});
    float nearest = 10.0f;
    for (int i = 0; i < 600; ++i) {
        corner.orders.step(corner.registry, 1.0f / 60.0f);
        nearest = std::min(nearest, glm::distance(corner.at(one), {2.0f, 2.0f}));
    }
    CHECK(glm::distance(corner.at(one), {3.5f, 3.5f}) < 0.1f);
    CHECK(nearest > 0.5f);

    const std::string wall = "......#.......";
    Field field({wall, wall, wall, wall, wall, std::string(14, '.'), std::string(14, '.')});
    for (int i = 0; i < 20; ++i) { // Nine wide
        field.unit(0.5f + static_cast<float>(i % 5), 1.5f + static_cast<float>(i / 5));
    }
    GroupOrders::Options options;
    options.spacing = 1.0f;
    options.facing = glm::vec2(0.0f, -1.0f);
    options.formation = Formation::Line;
    field.orders.move(field.registry, field.units, {5.5f, 0.0f, 1.5f}, options);
    for (const Entity e : field.units) {
        CHECK(field.registry.get<UnitOrders>(e).moves[0].place.x < 6.0f);
    }
}
