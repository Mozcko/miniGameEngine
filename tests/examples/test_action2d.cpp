// action2d (#226): rooms and exits, ability gating, combat, the mini-boss and save files – headless
#include <doctest/doctest.h>
#include <examples/action2d/Action2D.h>

#include <chrono>
#include <filesystem>

using namespace action2d;

namespace {
    void run(Game& game, const Input& input, int steps) {
        for (int i = 0; i < steps; ++i) game.step(input);
    }
    bool has(Game& game, EventKind kind) {
        for (const Event& e : game.events())
            if (e.kind == kind) return true;
        return false;
    }
} // namespace

TEST_CASE("action2d: rooms are 32×18, exits connect both ways at the same height") {
    for (const Room& room : rooms()) {
        CAPTURE(room.name);
        for (const std::string& row : room.rows) CHECK(row.size() == std::size_t(kRoomWidth));
        for (const Exit& exit : room.exits) {
            REQUIRE(exit.room >= 0);
            // The target room has an exit on the opposite side covering these rows, leading back here
            const Room& other = rooms()[std::size_t(exit.room)];
            bool back = false;
            for (const Exit& e : other.exits)
                back = back || (e.side == -exit.side && e.rowMin <= exit.rowMin && e.rowMax >= exit.rowMax &&
                                &rooms()[std::size_t(e.room)] == &room);
            CHECK(back);
        }
    }
    CHECK(rooms()[0].spawn.x > 0.0f);
    CHECK(rooms()[0].savePoints.size() == 1);
    CHECK(rooms()[2].dashPickups.size() == 1);
    CHECK(rooms()[4].enemies.size() == 1);
    CHECK(rooms()[4].enemies[0].first == 'B');
}

TEST_CASE("action2d: walking off the right edge enters the next room on its left") {
    Game game;
    run(game, {}, 30); // Land
    CHECK(game.player().grounded());
    CHECK(game.room() == 0);
    for (int i = 0; i < 60 * 8 && game.room() == 0; ++i) game.step({1.0f});
    CHECK(game.room() == 1);
    CHECK(game.player().box().center().x < 2.0f);
    CHECK(game.visited()[1]);
    // And back
    for (int i = 0; i < 60 * 2 && game.room() == 1; ++i) game.step({-1.0f});
    CHECK(game.room() == 0);
    CHECK(game.player().box().center().x > float(kRoomWidth) - 4.0f);
}

TEST_CASE("action2d: the gate blocks the lower path until the dash is picked up") {
    Game game;
    // Walk along the Hall floor to the gate
    game.teleport(1, {26.0f, 16.4f});
    run(game, {}, 20);
    game.events().clear();
    run(game, {1.0f}, 60 * 2);
    CHECK(game.room() == 1); // Stopped by the gate
    CHECK(game.player().box().max.x <= 31.0f + 1e-3f);
    CHECK(game.player().dashesLeft() == 0);

    // The dash in the Shrine
    const glm::vec2 pickup = rooms()[2].dashPickups[0];
    game.teleport(2, pickup + glm::vec2(-2.0f, 0.0f));
    run(game, {}, 10);
    run(game, {1.0f}, 30);
    CHECK(game.hasDash());
    CHECK(has(game, EventKind::GotDash));
    CHECK_FALSE(game.dashPickupPresent());

    game.teleport(1, {26.0f, 16.4f});
    run(game, {}, 20);
    run(game, {1.0f}, 60 * 2);
    CHECK(game.room() == 3); // Through the open gate into the Cave
    // Dash: a burst of speed
    game.teleport(3, {10.0f, 16.4f});
    run(game, {}, 20);
    game.events().clear();
    Input dash;
    dash.dash = true;
    dash.move = 1.0f;
    game.step(dash);
    CHECK(has(game, EventKind::Dash));
    CHECK(std::abs(game.player().velocity().x) > 15.0f);
}

TEST_CASE("action2d: attacks kill enemies, contact hurts, the boss sets its flag") {
    Game game;
    game.teleport(1, {3.0f, 16.4f});
    run(game, {}, 20);
    REQUIRE_FALSE(game.enemies().empty());
    // Face the first walker and swing until it dies (it walks into the sword)
    const int before = int(game.enemies().size());
    int kills = 0;
    for (int i = 0; i < 60 * 6 && kills == 0; ++i) {
        Input in;
        in.move = game.enemies()[0].center().x > game.player().box().center().x ? 0.2f : -0.2f;
        in.attack = i % 20 == 0;
        game.step(in);
        for (const Event& e : game.events()) kills += e.kind == EventKind::EnemyKilled;
        game.events().clear();
    }
    CHECK(kills == 1);
    CHECK(int(game.enemies().size()) == before); // Dead enemies stay in the list (not alive)
    CHECK(game.health() <= kMaxHealth);

    // Contact damage, knockback and invulnerability
    Game hurt;
    hurt.teleport(1, {3.0f, 16.4f});
    run(hurt, {}, 10);
    const int start = hurt.health();
    for (int i = 0; i < 60 * 8 && hurt.health() == start; ++i) hurt.step({});
    CHECK(hurt.health() == start - 1);
    CHECK(hurt.invulnerable() > 0.0f);

    // The boss: defeat sets the flag and it doesn't respawn
    Game boss;
    boss.teleport(4, {12.0f, 16.4f});
    run(boss, {}, 5);
    REQUIRE(boss.enemies().size() == 1);
    bool defeated = false;
    for (int i = 0; i < 60 * 60 && !defeated; ++i) {
        Input in;
        const glm::vec2 b = boss.enemies()[0].center();
        in.move = b.x > boss.player().box().center().x ? 0.3f : -0.3f;
        in.attack = i % 15 == 0;
        boss.step(in);
        defeated = boss.bossDefeated();
        if (boss.dead()) boss.restore(boss.saveState()); // Keep trying with full health
    }
    CHECK(defeated);
    boss.teleport(3, {5.0f, 16.4f});
    boss.teleport(4, {5.0f, 16.4f});
    CHECK(boss.enemies().empty());
}

TEST_CASE("action2d: saving at a save point and continuing from the file") {
    const auto path =
        std::filesystem::temp_directory_path() /
        ("action2d_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".sav");
    Game game;
    game.setSaveFile(path);
    game.setHasDash(true);
    run(game, {}, 30);
    // Walk to the save point and interact
    const glm::vec2 save = rooms()[0].savePoints[0];
    game.teleport(0, save + glm::vec2(0.0f, -0.1f));
    run(game, {}, 10);
    REQUIRE(game.nearSavePoint());
    Input interact;
    interact.interact = true;
    game.step(interact);
    CHECK(has(game, EventKind::Saved));
    REQUIRE(std::filesystem::exists(path));

    Game continued;
    continued.setSaveFile(path);
    std::string error;
    REQUIRE_MESSAGE(continued.loadFromFile(&error), error);
    CHECK(continued.room() == 0);
    CHECK(continued.hasDash());
    CHECK(glm::length(continued.player().box().center() - game.player().box().center()) < 0.5f);
    CHECK(continued.health() == kMaxHealth);

    SaveState state;
    CHECK_FALSE(SaveState::fromJson(mge::json::Value(1.0), state));
    mge::json::Value bad = game.saveState().toJson();
    bad.object()["room"] = 99;
    CHECK_FALSE(SaveState::fromJson(bad, state));
    std::filesystem::remove(path);
    Game missing;
    missing.setSaveFile(path);
    CHECK_FALSE(missing.loadFromFile(&error));
}

TEST_CASE("action2d: deterministic for the same inputs") {
    Game a, b;
    for (int i = 0; i < 600; ++i) {
        Input in;
        in.move = std::sin(float(i) * 0.05f);
        in.jump = (i / 40) % 2 == 0;
        in.attack = i % 30 == 0;
        a.step(in);
        b.step(in);
    }
    CHECK(a.player() == b.player());
    CHECK(a.room() == b.room());
    CHECK(a.health() == b.health());
}
