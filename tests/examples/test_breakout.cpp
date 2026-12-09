#include <doctest/doctest.h>
#include <examples/breakout/BreakoutLogic.h>

#include <cmath>

using namespace breakout;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    Input moveInput(float move) {
        Input input;
        input.move = move;
        return input;
    }

    Input launchInput() {
        Input input;
        input.launch = true;
        return input;
    }

    // Steps with no input until the predicate holds (or the step budget runs out)
    template <typename Predicate> int stepUntil(Breakout& game, Predicate done, int maxSteps) {
        for (int i = 0; i < maxSteps; i++) {
            if (done()) return i;
            game.step(Input{}, kDt);
        }
        return -1;
    }
}

TEST_CASE("A new game has a full wall, three lives and the ball on the paddle") {
    Breakout game;
    CHECK(game.state() == GameState::Serving);
    CHECK(game.lives() == kStartLives);
    CHECK(game.score() == 0);
    CHECK(game.bricksLeft() == kBrickColumns * kBrickRows);
    for (const Brick& brick : game.bricks()) {
        CHECK(brick.box.min.x >= 0.0f);
        CHECK(brick.box.max.x <= kFieldWidth);
    }
    CHECK(game.ballPosition().x == doctest::Approx(game.paddleX()));
}

TEST_CASE("The paddle moves with input and stays inside the field") {
    Breakout game;
    const float start = game.paddleX();
    game.step(moveInput(1.0f), kDt);
    CHECK(game.paddleX() == doctest::Approx(start + kPaddleSpeed * kDt));
    for (int i = 0; i < 200; i++) game.step(moveInput(-1.0f), kDt);
    CHECK(game.paddleBox().min.x == doctest::Approx(0.0f));
    // The served ball follows the paddle
    CHECK(game.ballPosition().x == doctest::Approx(game.paddleX()));
}

TEST_CASE("Launching sends the ball up and walls reflect it") {
    Breakout game;
    game.step(launchInput(), kDt);
    CHECK(game.state() == GameState::Playing);
    CHECK(game.ballVelocity().y < 0.0f);

    game.setBall({kFieldWidth - 6.0f, 200.0f}, {300.0f, 0.0f});
    StepEvents events = game.step(Input{}, kDt);
    CHECK(events.wallBounces == 1);
    CHECK(game.ballVelocity().x < 0.0f);
    CHECK(game.ballPosition().x <= kFieldWidth - kBallRadius);

    game.setBall({100.0f, 6.0f}, {0.0f, -300.0f});
    events = game.step(Input{}, kDt);
    CHECK(events.wallBounces == 1);
    CHECK(game.ballVelocity().y > 0.0f);
}

TEST_CASE("The paddle bounce angle depends on where the ball lands") {
    auto bounceAt = [](float offset) {
        Breakout game;
        const float x = game.paddleX() + offset;
        game.setBall({x, kPaddleY - kBallRadius - 1.0f}, {0.0f, 200.0f});
        const StepEvents events = game.step(Input{}, kDt);
        REQUIRE(events.paddleBounce);
        return game.ballVelocity();
    };
    const glm::vec2 centre = bounceAt(0.0f);
    CHECK(centre.x == doctest::Approx(0.0f));
    CHECK(centre.y < 0.0f);
    const glm::vec2 right = bounceAt(kPaddleWidth * 0.4f);
    const glm::vec2 left = bounceAt(-kPaddleWidth * 0.4f);
    CHECK(right.x > 0.0f);
    CHECK(left.x == doctest::Approx(-right.x));
    const glm::vec2 edge = bounceAt(kPaddleWidth * 0.5f);
    CHECK(edge.x > right.x);
    CHECK(std::atan2(edge.x, -edge.y) == doctest::Approx(kMaxBounceAngle));
}

TEST_CASE("Hitting a brick breaks it, scores and reflects the ball") {
    Breakout game;
    // A bottom-row brick (one hit), straight from below
    const Brick target = game.bricks().back();
    const glm::vec2 below{(target.box.min.x + target.box.max.x) * 0.5f,
                          target.box.max.y + kBallRadius + 2.0f};
    game.setBall(below, {0.0f, -240.0f});
    const int steps = stepUntil(game, [&] { return game.bricksLeft() < kBrickColumns * kBrickRows; }, 30);
    CHECK(steps > 0);
    CHECK(game.score() == brickPoints(target.row));
    CHECK(game.ballVelocity().y > 0.0f);
    CHECK(glm::length(game.ballVelocity()) == doctest::Approx(240.0f + kBallSpeedUp));
}

TEST_CASE("Top-row bricks take two hits and are worth the most") {
    CHECK(brickPoints(0) > brickPoints(kBrickRows - 1));
    Breakout game;
    const Brick target = game.bricks().front();
    REQUIRE(target.hits == 2);
    // From above: the gap between rows is narrower than the ball
    const glm::vec2 above{(target.box.min.x + target.box.max.x) * 0.5f,
                          target.box.min.y - kBallRadius - 1.0f};
    game.setBall(above, {0.0f, 200.0f});
    StepEvents events = game.step(Input{}, kDt);
    CHECK(events.bricksHit == 1);
    CHECK(events.bricksBroken == 0);
    CHECK(game.bricks().front().hits == 1);
    CHECK(game.ballVelocity().y < 0.0f);
    game.setBall(above, {0.0f, 200.0f});
    events = game.step(Input{}, kDt);
    CHECK(events.bricksBroken == 1);
    CHECK(game.score() == brickPoints(0));
}

TEST_CASE("A fast ball never tunnels through a brick") {
    Breakout game;
    const Brick target = game.bricks().back();
    const glm::vec2 below{(target.box.min.x + target.box.max.x) * 0.5f, target.box.max.y + 30.0f};
    // 3000 px/s covers 50 px per step: far more than the brick height
    game.setBall(below, {0.0f, -3000.0f});
    const StepEvents events = game.step(Input{}, kDt);
    CHECK(events.bricksHit == 1);
    CHECK(game.ballPosition().y > target.box.max.y);
}

TEST_CASE("Missing the ball costs a life and the third miss ends the game") {
    Breakout game;
    for (int life = kStartLives; life > 0; life--) {
        game.setBall({20.0f, kFieldHeight}, {0.0f, 300.0f});
        const StepEvents events = game.step(Input{}, kDt);
        CHECK(events.lifeLost);
        CHECK(game.lives() == life - 1);
        CHECK(events.lost == (life == 1));
    }
    CHECK(game.state() == GameState::Lost);
    // Nothing moves after game over, R restarts
    game.step(moveInput(1.0f), kDt);
    Input restart;
    restart.restart = true;
    game.step(restart, kDt);
    CHECK(game.state() == GameState::Serving);
    CHECK(game.lives() == kStartLives);
    CHECK(game.score() == 0);
}

TEST_CASE("Pause freezes the simulation until toggled again") {
    Breakout game;
    game.step(launchInput(), kDt);
    Input pause;
    pause.pause = true;
    game.step(pause, kDt);
    REQUIRE(game.paused());
    const glm::vec2 before = game.ballPosition();
    for (int i = 0; i < 10; i++) game.step(moveInput(1.0f), kDt);
    CHECK(game.ballPosition() == before);
    game.step(pause, kDt);
    CHECK_FALSE(game.paused());
    game.step(Input{}, kDt);
    CHECK(game.ballPosition() != before);
}

TEST_CASE("The autopilot clears the wall deterministically and the ball stays in the field") {
    auto play = [](Breakout& game) {
        int steps = 0;
        for (; steps < 60 * 60 * 10 && game.state() != GameState::Won && game.state() != GameState::Lost;
             steps++) {
            game.step(autopilot(game), kDt);
            const glm::vec2 p = game.ballPosition();
            REQUIRE(p.x >= kBallRadius - 1e-3f);
            REQUIRE(p.x <= kFieldWidth - kBallRadius + 1e-3f);
            REQUIRE(p.y >= kBallRadius - 1e-3f);
            for (const Brick& brick : game.bricks()) {
                const glm::vec2 closest = glm::clamp(p, brick.box.min, brick.box.max);
                REQUIRE(glm::length(p - closest) >= kBallRadius - 1e-3f);
            }
        }
        return steps;
    };
    Breakout first;
    Breakout second;
    const int stepsFirst = play(first);
    const int stepsSecond = play(second);
    CHECK(first.state() == GameState::Won);
    CHECK(first.score() == second.score());
    CHECK(stepsFirst == stepsSecond);
    MESSAGE("autopilot cleared the wall in ", stepsFirst / 60, " s, lives left ", first.lives());
}
