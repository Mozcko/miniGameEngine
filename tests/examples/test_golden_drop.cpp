#include <doctest/doctest.h>

#include <examples/golden_drop/GoldenDrop.h>

// The levels of the physics puzzle (#510) can be solved, and lost

using golden_drop::Material;
using golden_drop::Puzzle;
using golden_drop::State;

namespace {

    void run(Puzzle& puzzle, int steps) {
        for (int i = 0; i < steps; ++i) {
            puzzle.step(1.0f / 60.0f);
        }
    }

    // Clicks on the wooden piece number `index` of those that are left
    bool takeWood(Puzzle& puzzle, int index) {
        for (const golden_drop::Piece& piece : puzzle.pieces()) {
            if (piece.material == Material::Wood && index-- == 0) {
                return puzzle.click(puzzle.pose(piece.entity).position);
            }
        }
        return false;
    }

    bool cut(Puzzle& puzzle, std::size_t index) {
        const golden_drop::Rope rope = puzzle.ropes().at(index);
        return puzzle.click((rope.top + puzzle.pose(rope.load).position) * 0.5f);
    }

} // namespace

TEST_CASE("golden_drop: nothing happens until the player does something") {
    for (int level = 0; level < golden_drop::kLevelCount; ++level) {
        Puzzle puzzle(level);
        run(puzzle, 60);
        const glm::vec2 before = puzzle.ball();
        run(puzzle, 600);
        CHECK(puzzle.state() == State::Playing);
        CHECK(glm::length(puzzle.ball() - before) < 0.15f);
        CHECK_FALSE(puzzle.click({0.2f, 0.2f}));
        CHECK(puzzle.clicks() == 0);
    }
}

TEST_CASE("golden_drop: level 1, taking the pile away from below") {
    Puzzle puzzle(0);
    run(puzzle, 60);
    while (takeWood(puzzle, 0)) {
        run(puzzle, 90);
    }
    run(puzzle, 300);
    CHECK(puzzle.state() == State::Won);
}

TEST_CASE("golden_drop: level 2, first what is in the way and then the wedge") {
    Puzzle puzzle(1);
    run(puzzle, 60);
    REQUIRE(takeWood(puzzle, 2));
    REQUIRE(takeWood(puzzle, 1));
    run(puzzle, 20);
    REQUIRE(takeWood(puzzle, 0));
    run(puzzle, 600);
    CHECK(puzzle.state() == State::Won);
    CHECK(puzzle.clicks() == 3);

    Puzzle hasty(1);
    run(hasty, 60);
    REQUIRE(takeWood(hasty, 0));
    run(hasty, 600);
    CHECK(hasty.state() == State::Lost);
    CHECK_FALSE(takeWood(hasty, 0)); // Too late
}

TEST_CASE("golden_drop: level 3, the second rope in time") {
    for (const int wait : {30, 100}) {
        Puzzle puzzle(2);
        run(puzzle, 30);
        REQUIRE(cut(puzzle, 1));
        run(puzzle, wait);
        REQUIRE(cut(puzzle, 0));
        run(puzzle, 600);
        CHECK(puzzle.state() == (wait == 100 ? State::Won : State::Lost));
    }
}

TEST_CASE("golden_drop: level 4, the seesaw throws the ball up through the pad") {
    Puzzle puzzle(3);
    run(puzzle, 60);
    CHECK(puzzle.ball().y > puzzle.pad().max.y);
    CHECK_FALSE(puzzle.click(puzzle.ball())); // It's made of gold
    REQUIRE(cut(puzzle, 0));
    run(puzzle, 600);
    CHECK(puzzle.state() == State::Won);
    CHECK(puzzle.ball().y < puzzle.pad().min.y);
}
