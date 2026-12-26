#include <doctest/doctest.h>
#include <examples/platformer2d/Platformer.h>
#include <mge/core/Application.h>
#include <mge/core/Assets.h>
#include <mge/core/Clock.h>

#include <string>

using namespace platformer;

namespace {
    // A 12-tile floor with a pit, a coin above, and an enemy
    const char* kSmallLevel = "#BIOME GRASS\n"
                              "............\n"
                              "............\n"
                              ".@..?....E..\n"
                              "............\n"
                              "GGGG[-]GG.GG\n"
                              "DDDD...DD.DD\n";

    Platformer smallGame() {
        std::string error;
        auto level = parseLevel(kSmallLevel, &error);
        REQUIRE_MESSAGE(level.has_value(), error);
        return Platformer(std::move(*level));
    }

    // Runs n steps of 1/60 s with the same input; returns accumulated events
    StepEvents run(Platformer& game, const PlayerInput& input, int steps) {
        StepEvents total;
        for (int i = 0; i < steps; i++) {
            const StepEvents e = game.step(input, 1.0f / 60.0f);
            total.coins += e.coins;
            total.jumped = total.jumped || e.jumped;
            total.died = total.died || e.died;
            total.finished = total.finished || e.finished;
        }
        return total;
    }
}

TEST_CASE("parseLevel reads biome, tiles, spawn, items, and enemies") {
    std::string error;
    const auto level = parseLevel(kSmallLevel, &error);
    REQUIRE_MESSAGE(level.has_value(), error);
    CHECK(level->biome == "GRASS");
    CHECK(level->width == 12);
    CHECK(level->height == 6);
    CHECK(level->spawn == glm::ivec2(1, 2));
    REQUIRE(level->items.size() == 1);
    CHECK(level->items[0].cell == glm::ivec2(4, 2));
    CHECK(level->items[0].kind == ItemKind::Coin);
    REQUIRE(level->enemies.size() == 1);
    CHECK(level->at(0, 4) == Tile::Ground);
    CHECK(level->at(4, 4) == Tile::BridgeLeft);
    CHECK(level->at(5, 4) == Tile::Bridge);
    CHECK(level->at(0, 5) == Tile::Dirt);
    CHECK(level->at(9, 4) == Tile::Empty); // The pit
    CHECK(level->at(1, 2) == Tile::Empty); // '@' is not solid
    CHECK_FALSE(level->solid(-1, 4));      // Out of bounds: empty
    CHECK_FALSE(level->solid(0, 100));
    // The terrain is an mge::Tilemap (#216): one layer, tile id = Tile, 32-pixel tiles
    CHECK(level->map.size() == glm::ivec2(12, 6));
    CHECK(level->map.tileSize() == glm::ivec2(kTilePixels));
    CHECK(level->map.get(Level::kTerrainLayer, {0, 4}) == mge::TileId(Tile::Ground));
}

TEST_CASE("parseLevel rejects levels without rows, without spawn, or with unknown characters") {
    std::string error;
    CHECK_FALSE(parseLevel("", &error));
    CHECK_FALSE(parseLevel("#BIOME ICE\n", &error));
    CHECK_FALSE(parseLevel("....\nGGGG\n", &error));
    CHECK(error.find('@') != std::string::npos);
    CHECK_FALSE(parseLevel(".@.X\nGGGG\n", &error));
    CHECK(error.find("'X'") != std::string::npos);
    CHECK(parseLevel(".@\r\nGG\r\n")); // Windows line endings
}

TEST_CASE("All four levels in assets/levels can be loaded") {
    for (int i = 1; i <= 4; i++) {
        CAPTURE(i);
        std::string error;
        const auto level = loadLevel("levels/level" + std::to_string(i) + ".txt", &error);
        REQUIRE_MESSAGE(level.has_value(), error);
        CHECK(level->height == 10);
        CHECK(level->width >= 68);
        CHECK_FALSE(level->biome.empty());
        CHECK_FALSE(level->items.empty());
    }
}

TEST_CASE("loadLevel with nonexistent file returns nullopt and reports error") {
    std::string error;
    CHECK_FALSE(loadLevel("levels/no_existe.txt", &error).has_value());
    CHECK(error.find("failed to open") != std::string::npos);
}

TEST_CASE("Player falls to the floor, walks, jumps, and does not pass through walls") {
    Platformer game = smallGame();
    run(game, {}, 60);
    CHECK(game.grounded());
    // Standing on row 4: feet at y = 4
    CHECK(game.playerPosition().y + Platformer::kPlayerSize.y == doctest::Approx(4.0f).epsilon(1e-3));

    const float startX = game.playerPosition().x;
    run(game, {1.0f, false}, 10);
    CHECK(game.playerPosition().x > startX + 0.5f);

    const StepEvents jump = run(game, {0.0f, true}, 1);
    CHECK(jump.jumped);
    CHECK_FALSE(game.grounded());
    float top = game.playerPosition().y;
    for (int i = 0; i < 40; i++) {
        game.step({}, 1.0f / 60.0f);
        top = std::min(top, game.playerPosition().y);
    }
    CHECK(top < 4.0f - Platformer::kPlayerSize.y - 2.0f); // Jump higher than two tiles
    run(game, {}, 60);
    CHECK(game.grounded());

    // To the left, the invisible boundary wall
    run(game, {-1.0f, false}, 120);
    CHECK(game.playerPosition().x == doctest::Approx(0.0f).epsilon(1e-3)); // Collision skin
}

TEST_CASE("Coins on touch, falling into pits, and reaching the goal") {
    Platformer game = smallGame();
    run(game, {}, 30);
    // Jump to the coin at tile (4, 2)
    StepEvents events = run(game, {1.0f, false}, 20);
    events = run(game, {0.4f, true}, 30);
    CHECK(game.coins() == 1);
    CHECK(game.collected(0));
    CHECK(events.coins == 1);
    CHECK(run(game, {}, 60).coins == 0); // Not counted twice

    // Walking right: the enemy (fell to the floor in column 9, which is the pit -> bottom of the level)
    // or the pit sends you back to spawn
    events = run(game, {1.0f, false}, 240);
    CHECK(events.died);
    CHECK(game.deaths() >= 1);
}

TEST_CASE("Reaching the right edge finishes the level") {
    auto level = parseLevel(".@......\nGGGGGGGG\n");
    REQUIRE(level);
    Platformer game(std::move(*level));
    CHECK(run(game, {1.0f, false}, 120).finished);
}

namespace {
    // The game without a window: a player who isn't good at it, or the one of a replay
    class PlatformerRun : public mge::Application {
    public:
        explicit PlatformerRun(float gravity = 1.0f) : m_game(smallGame()), m_timeScale(gravity) {
            setClock(std::make_unique<mge::ManualClock>(1.0 / 75.0)); // Not the 60 of the simulation
            replay().setInput(&m_input);
            replay().setStateHash([this] {
                return mge::StateHash()
                    .add(m_game.playerPosition())
                    .add(m_game.playerVelocity())
                    .add(m_game.coins())
                    .add(m_game.deaths())
                    .value();
            });
        }
        const Platformer& game() const { return m_game; }

    protected:
        void onFixedUpdate(float dt) override {
            const PlayerInput input{m_input.isDown(mge::Key::D) ? 1.0f : 0.0f,
                                    m_input.isDown(mge::Key::Space)};
            m_game.step(input, dt * m_timeScale);
        }
        void onUpdate(float) override { // For the next frame
            if (replay().playing()) return;
            const std::uint64_t frame = getFrameCount();
            m_input.beginFrame();
            m_input.setKey(mge::Key::D, frame % 50 < 40);
            m_input.setKey(mge::Key::Space, frame % 37 < 9);
            if (frame == 400) requestStop();
        }

    private:
        Platformer m_game;
        float m_timeScale;
        mge::InputState m_input;
    };
} // namespace

TEST_CASE("A recorded game does the same when it is played back, and a changed one doesn't (#537)") {
    const auto file = std::filesystem::temp_directory_path() / "mge-platformer.replay";
    PlatformerRun recorded;
    REQUIRE(recorded.replay().record(file));
    CHECK(recorded.run() == 0);
    CHECK(recorded.game().deaths() > 0); // Something happened
    CHECK(recorded.game().coins() > 0);

    PlatformerRun played;
    REQUIRE(played.replay().play(file));
    CHECK(played.run() == 0);
    CHECK(played.replay().frame() == 401);
    CHECK(played.game().playerPosition() == recorded.game().playerPosition());
    CHECK(played.game().deaths() == recorded.game().deaths());

    PlatformerRun changed(1.001f);
    REQUIRE(changed.replay().play(file));
    CHECK(changed.run() == 1);
    CHECK(changed.replay().divergedAt() > 0);
    CHECK(changed.replay().divergedAt() < 10);
    std::filesystem::remove(file);
}
