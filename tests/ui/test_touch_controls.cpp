// Sticks and buttons on the screen (#536), with touches from the mouse as in ui_demo
#include <doctest/doctest.h>
#include <mge/core/Touch.h>
#include <mge/ui/Ui.h>

#include <algorithm>
#include <vector>

using namespace mge;
using namespace mge::ui;

namespace {
    const glm::vec2 kScreen{800.0f, 600.0f};
    const Rect kLeftHalf{{0.0f, 100.0f}, {400.0f, 500.0f}};
    const Rect kJump{{700.0f, 500.0f}, {80.0f, 80.0f}};

    // A game with a stick at the left, a button at the right, and one over the area of the stick
    struct Game {
        InputState input;
        Context ui;
        glm::vec2 stick{0.0f};
        TouchButton jump;
        TouchButton menu;
        bool modal = false;

        template <typename Fingers> void frame(Fingers fingers) {
            input.beginFrame();
            fingers(input);
            ui.begin(kScreen, uiInputFrom(input));
            stick = ui.touchStick("move", kLeftHalf);
            jump = ui.touchButton("A##jump", kJump);
            menu = ui.touchButton("II", Rect{{10.0f, 110.0f}, {40.0f, 40.0f}});
            if (modal) {
                ui.beginModal("pause", "Pause");
                ui.endModal();
            }
            ui.end();
        }
    };
}

TEST_CASE("UI touch: the stick begins where the thumb lands and goes from -1 to 1") {
    Game game;
    const auto still = [](InputState&) {};
    game.frame(still);
    CHECK(game.stick == glm::vec2(0.0f));
    const auto circles = std::count_if(game.ui.drawList().begin(), game.ui.drawList().end(),
                                       [](const auto& c) { return c.kind == DrawCommand::Kind::Circle; });
    CHECK(circles == 4); // Two of the stick, and the buttons

    game.frame([](InputState& in) { in.setTouch(1, 200, 400); });
    CHECK(game.stick == glm::vec2(0.0f));
    CHECK(game.ui.wantsMouse()); // A click there isn't for the game
    CHECK(game.ui.wantsTouch(*game.input.touch(1)));
    game.frame([](InputState& in) { in.setTouch(1, 206, 400); }); // Within the dead zone
    CHECK(game.stick == glm::vec2(0.0f));
    game.frame([](InputState& in) { in.setTouch(1, 230, 400); }); // Half of its 60 pixels
    CHECK(game.stick.x == doctest::Approx((0.5f - 0.15f) / 0.85f));
    CHECK(game.stick.y == 0.0f);
    game.frame([](InputState& in) { in.setTouch(1, 200, 100); }); // Farther than it goes, up
    CHECK(game.stick.x == doctest::Approx(0.0f));
    CHECK(game.stick.y == doctest::Approx(-1.0f));
    game.frame([](InputState& in) { in.setTouch(1, 700, 400); }); // Out of the area, but it's the same thumb
    CHECK(game.stick.x == doctest::Approx(1.0f));
    game.frame([](InputState& in) { in.endTouch(1); });
    CHECK(game.stick == glm::vec2(0.0f));
    game.frame([](InputState& in) { in.setTouch(2, 600, 300); }); // Not in its area
    CHECK(game.stick == glm::vec2(0.0f));
    CHECK_FALSE(game.ui.wantsTouch(*game.input.touch(2)));
}

TEST_CASE("UI touch: buttons with the stick at the same time, and before it where they overlap") {
    Game game;
    game.frame([](InputState& in) { in.setTouch(1, 200, 400); });
    game.frame([](InputState& in) {
        in.setTouch(1, 260, 400);
        in.setTouch(2, 740, 540);
    });
    CHECK(game.stick.x == doctest::Approx(1.0f));
    CHECK(game.jump);
    CHECK(game.jump.down);
    game.frame([](InputState&) {});
    CHECK(game.jump.down);
    CHECK_FALSE(game.jump.pressed);
    game.frame([](InputState& in) { in.endTouch(2); });
    CHECK(game.jump.released);
    CHECK_FALSE(game.jump.down);
    CHECK(game.stick.x == doctest::Approx(1.0f));
    game.frame([](InputState& in) { in.endTouch(1); });

    game.frame([](InputState& in) { in.setTouch(3, 30, 130); });
    CHECK(game.menu.pressed);
    game.frame([](InputState& in) { in.setTouch(3, 200, 130); });
    CHECK(game.stick == glm::vec2(0.0f));

    game.modal = true; // Everything else waits
    game.frame([](InputState& in) { in.endTouch(3); });
    game.frame([](InputState& in) {
        in.setTouch(4, 200, 400);
        in.setTouch(5, 740, 540);
    });
    CHECK_FALSE(game.jump.down);
    CHECK(game.ui.wantsTouch(*game.input.touch(4)));
    game.frame([](InputState& in) { in.setTouch(4, 300, 400); });
    CHECK(game.stick == glm::vec2(0.0f));
}

TEST_CASE("UI touch: with the mouse, as in the demo with MGE_MOUSE_TOUCH=1") {
    Game game;
    MouseTouch mouse;
    const auto at = [&](float x, float y, bool down) {
        game.frame([&](InputState& in) {
            in.setMousePosition(x, y);
            in.setMouseButton(MouseButton::Left, down);
            mouse.update(in, {kScreen.x, kScreen.y});
        });
    };
    at(200, 400, true);
    at(200, 460, true);
    CHECK(game.stick.y == doctest::Approx(1.0f));
    at(200, 460, false);
    CHECK(game.stick == glm::vec2(0.0f));
    at(740, 540, true);
    CHECK(game.jump.pressed);
    at(740, 540, false);
    CHECK(game.jump.released);
}

TEST_CASE("UI touch: a label longer than its button shrinks to fit") {
    Context ui;
    ui.begin(kScreen, {});
    ui.touchButton("A", {{0.0f, 0.0f}, {120.0f, 120.0f}});
    ui.touchButton("Inventory", {{200.0f, 0.0f}, {120.0f, 120.0f}});
    ui.end();
    std::vector<float> scales;
    for (const DrawCommand& command : ui.drawList()) {
        if (command.kind != DrawCommand::Kind::Text) continue;
        scales.push_back(command.scale);
        CHECK(lineWidth(*command.font, command.text, command.scale) <= 0.85f * 120.0f);
    }
    CHECK(scales == std::vector<float>{2.0f, 1.0f});
}
