#include <doctest/doctest.h>

#include <examples/outpost/Outpost.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <vector>

using namespace outpost;

namespace {
    constexpr float kStep = 1.0f / 60.0f;
    glm::vec3 position(Game& game, mge::Entity entity) {
        return game.registry().get<mge::Transform>(entity).position;
    }
}

TEST_CASE("Outpost: the start") {
    Game game;
    CHECK(game.soldiers(kPlayer).size() == 8);
    CHECK(game.soldiers(kEnemy).size() == 9);
    CHECK(game.towers().size() == 3);
    CHECK(game.rocks().size() > 400);
    CHECK(game.seen(game.base()));
    for (const mge::Entity tower : game.towers()) {
        CHECK_FALSE(game.seen(tower)); // In the fog
    }
    // There is a way to each tower: its neighbours are in reach
    std::vector<mge::Entity> one{game.soldiers(kPlayer).front()};
    for (const mge::Entity tower : game.towers()) {
        const glm::vec3 at = position(game, tower);
        game.orders().move(game.registry(), one, at);
        const glm::vec2 goal = game.registry().get<mge::UnitOrders>(one[0]).moves[0].goal;
        CHECK(glm::distance(goal, glm::vec2(at.x, at.z)) < 1.5f);
    }
}

TEST_CASE("Outpost: a soldier shoots who it sees, and stands still for it") {
    Game game;
    const mge::Entity tower = game.towers()[0];
    const glm::vec3 at = position(game, tower);
    const mge::Entity soldier = game.soldiers(kPlayer).front();
    game.registry().get<mge::Transform>(soldier).position = at + glm::vec3(0.0f, 0.0f, 4.0f);
    game.registry().get<Fighter>(soldier).health = 1000.0f;
    game.orders().move(game.registry(), {soldier}, at + glm::vec3(0.0f, 0.0f, -4.0f));
    bool ours = false, theirs = false;
    for (int i = 0; i < 120; ++i) {
        game.step(kStep);
        for (const Shot& shot : game.takeShots()) {
            ours |= shot.team == kPlayer;
            theirs |= shot.team == kEnemy;
        }
    }
    CHECK(ours);
    CHECK(theirs);
    CHECK(game.seen(tower));
    CHECK(game.registry().get<mge::UnitOrders>(soldier).hold);
    CHECK(position(game, soldier).z > at.z + 2.0f);
    // It leaves: the tower stays on the map, the soldiers don't
    game.registry().destroy(soldier);
    game.step(kStep);
    CHECK(game.seen(tower));
    for (const mge::Entity enemy : game.soldiers(kEnemy)) {
        CHECK_FALSE(game.seen(enemy));
    }
}

TEST_CASE("Outpost: the autopilot wins, always in the same way") {
    float ended[2] = {};
    int kills[2] = {};
    for (int run = 0; run < 2; ++run) {
        Game game;
        while (!game.won() && !game.lost() && game.time() < 420.0f) {
            game.autopilot();
            game.step(kStep);
        }
        CHECK(game.won());
        CHECK(game.kills() > 9);
        ended[run] = game.time();
        kills[run] = game.kills();
        game.step(kStep);
        CHECK(game.time() == ended[run]); // It's over
    }
    CHECK(ended[0] == ended[1]);
    CHECK(kills[0] == kills[1]);
    MESSAGE("won after ", ended[0], " s with ", kills[0], " kills");
}

TEST_CASE("Outpost: without a player it is lost") {
    Game game;
    while (!game.lost() && game.time() < 900.0f) {
        for (const mge::Entity soldier : game.soldiers(kPlayer)) {
            game.registry().destroy(soldier);
        }
        game.step(kStep);
    }
    CHECK(game.lost());
    CHECK_FALSE(game.won());
}
