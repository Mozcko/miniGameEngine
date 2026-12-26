// Touch points and gestures (#536)
#include <doctest/doctest.h>
#include <mge/core/Touch.h>

#include <glm/glm.hpp>

#include <cmath>
#include <vector>

using namespace mge;

namespace {
    constexpr float kFrame = 1.0f / 60.0f;

    // Frames of a hand: fingers() moves them, and what was seen stays in `events`
    struct Hand {
        InputState input;
        Gestures gestures;
        std::vector<Gesture> events;

        template <typename Fingers> void frame(Fingers fingers, float dt = kFrame) {
            input.beginFrame();
            fingers(input);
            gestures.update(input, dt);
            events.insert(events.end(), gestures.events().begin(), gestures.events().end());
        }
        void wait(float seconds) {
            for (float t = 0.0f; t < seconds; t += kFrame) frame([](InputState&) {});
        }
        void tap(float x, float y) {
            frame([&](InputState& in) { in.setTouch(1, x, y); });
            wait(0.05f);
            frame([&](InputState& in) { in.endTouch(1); });
        }
        // From a to b in so many frames, and up
        void drag(glm::vec2 a, glm::vec2 b, int frames) {
            for (int i = 0; i <= frames; i++) {
                const glm::vec2 p = glm::mix(a, b, float(i) / float(frames));
                frame([&](InputState& in) { in.setTouch(1, p.x, p.y); });
            }
            frame([](InputState& in) { in.endTouch(1); });
        }
    };
}

TEST_CASE("InputState: fingers begin, move and end, each with its own edges (#536)") {
    InputState input;
    input.beginFrame();
    CHECK(input.touches().empty());
    input.setTouch(7, 10.0f, 20.0f, 0.5f);
    input.setTouch(9, 100.0f, 20.0f);
    REQUIRE(input.touches().size() == 2);
    CHECK(input.touch(7)->began);
    CHECK(input.touch(7)->pressure == 0.5f);
    CHECK(input.touch(8) == nullptr);
    CHECK(input.lastUsedDevice() == InputDevice::Touch);
    // The mouse that SDL moves with the first finger isn't another device
    input.setMouseButton(MouseButton::Left, true);
    input.addMouseDelta(3.0f, 0.0f);
    CHECK(input.lastUsedDevice() == InputDevice::Touch);

    input.beginFrame();
    input.setTouch(7, 15.0f, 20.0f);
    input.setTouch(7, 18.0f, 21.0f);
    CHECK_FALSE(input.touch(7)->began);
    CHECK(input.touch(7)->delta.x == 8.0f);
    CHECK(input.touch(7)->delta.y == 1.0f);
    CHECK(input.touch(7)->start.x == 10.0f);
    CHECK(input.touch(9)->delta.x == 0.0f);
    input.endTouch(9);
    CHECK(input.touch(9)->ended);

    input.beginFrame();
    CHECK(input.touch(9) == nullptr);
    CHECK(input.touch(7)->delta.x == 0.0f);
    input.clear(); // Without the focus
    CHECK(input.touch(7)->cancelled);
    // Down and up between two frames, and more fingers than there are
    for (std::uint64_t id = 20; id < 40; id++) input.setTouch(id, 0.0f, 0.0f);
    CHECK(input.touches().size() == InputState::kMaxTouches);
    input.endTouch(20);
    CHECK((input.touch(20)->began && input.touch(20)->ended));
    input.beginFrame();
    CHECK(input.touches().size() == InputState::kMaxTouches - 2);

    input.clear();
    input.beginFrame();
    input.setKey(Key::A, true);
    CHECK(input.lastUsedDevice() == InputDevice::KeyboardMouse);
}

TEST_CASE("Gestures: taps, double taps and what isn't one") {
    Hand hand;
    hand.tap(100, 100);
    REQUIRE(hand.events.size() == 1);
    CHECK(hand.events[0].type == GestureType::Tap);
    CHECK(hand.events[0].taps == 1);
    CHECK(hand.events[0].position.x == 100.0f);
    hand.wait(0.1f);
    hand.tap(110, 95);
    hand.wait(0.1f);
    hand.tap(105, 95);
    REQUIRE(hand.events.size() == 3);
    CHECK(hand.events[1].taps == 2);
    CHECK(hand.events[2].taps == 3);
    hand.wait(0.1f);
    hand.tap(300, 95); // Elsewhere
    CHECK(hand.events.back().taps == 1);
    hand.wait(0.5f); // Too late
    hand.tap(300, 95);
    CHECK(hand.events.back().taps == 1);
    CHECK(hand.events.size() == 5);

    hand.events.clear();
    hand.drag({100, 100}, {130, 100}, 6); // Neither still nor far
    CHECK(hand.events.empty());
    hand.frame([](InputState& in) { in.setTouch(1, 5, 5); });
    hand.frame([](InputState& in) { in.endTouch(1, true); });
    CHECK(hand.events.empty());
    // In one frame, when the game is slow
    hand.wait(1.0f);
    hand.frame([](InputState& in) {
        in.setTouch(4, 50, 50);
        in.endTouch(4);
    });
    REQUIRE(hand.events.size() == 1);
    CHECK(hand.events[0].type == GestureType::Tap);
}

TEST_CASE("Gestures: a long press is told once, while the finger is down") {
    Hand hand;
    hand.frame([](InputState& in) { in.setTouch(1, 40, 40); });
    hand.wait(0.4f);
    CHECK(hand.events.empty());
    hand.frame([](InputState& in) { in.setTouch(1, 44, 41); }); // Fingers tremble
    hand.wait(0.6f);
    REQUIRE(hand.events.size() == 1);
    CHECK(hand.events[0].type == GestureType::LongPress);
    CHECK(hand.events[0].seconds == doctest::Approx(0.5f).epsilon(0.05));
    hand.frame([](InputState& in) { in.endTouch(1); });
    CHECK(hand.events.size() == 1); // And it isn't a tap
}

TEST_CASE("Gestures: swipes have a direction and a speed, slow ones are dragging") {
    Hand hand;
    hand.drag({100, 100}, {220, 110}, 12);
    REQUIRE(hand.events.size() == 1);
    CHECK(hand.events[0].type == GestureType::Swipe);
    CHECK(hand.events[0].direction().x == 1.0f);
    CHECK(hand.events[0].direction().y == 0.0f);
    CHECK(hand.events[0].velocity().x == doctest::Approx(120.0f / (13 * kFrame)));
    hand.drag({100, 300}, {90, 200}, 8);
    REQUIRE(hand.events.size() == 2);
    CHECK(hand.events[1].direction().y == -1.0f);
    hand.drag({100, 100}, {300, 100}, 60);
    CHECK(hand.events.size() == 2);
}

TEST_CASE("Gestures: one finger pans, two of them pinch and turn") {
    Hand hand;
    // Nothing while it could be a tap; then all that it moves
    hand.frame([](InputState& in) { in.setTouch(1, 100, 100); });
    hand.frame([](InputState& in) { in.setTouch(1, 105, 100); });
    CHECK(hand.gestures.transform().fingers == 1);
    CHECK(hand.gestures.transform().pan.x == 0.0f);
    hand.frame([](InputState& in) { in.setTouch(1, 125, 100); });
    CHECK(hand.gestures.transform().pan.x == 20.0f);

    // A second one, 100 pixels away: no jump
    hand.frame([](InputState& in) { in.setTouch(2, 225, 100); });
    CHECK(hand.gestures.transform().fingers == 2);
    CHECK(hand.gestures.transform().center.x == 175.0f);
    CHECK(hand.gestures.transform().scale == 1.0f);
    float scale = 1.0f;
    float rotation = 0.0f;
    glm::vec2 pan{0.0f};
    const auto follow = [&] {
        const TouchTransform& now = hand.gestures.transform();
        scale *= now.scale;
        rotation += now.rotation;
        pan += glm::vec2(now.pan.x, now.pan.y);
    };
    for (int i = 1; i <= 50; i++) { // Apart, to three times the distance
        hand.frame([&](InputState& in) {
            in.setTouch(1, 125.0f - 2.0f * float(i), 100);
            in.setTouch(2, 225.0f + 2.0f * float(i), 100);
        });
        follow();
    }
    CHECK(scale == doctest::Approx(3.0f).epsilon(0.15)); // Without the first pixels
    CHECK(rotation == 0.0f);
    CHECK(glm::length(pan) < 1e-3f);

    scale = 1.0f;
    for (int i = 1; i <= 45; i++) { // A quarter turn, clockwise: from the right to the bottom
        const float angle = glm::radians(2.0f * float(i));
        const glm::vec2 way = 150.0f * glm::vec2(std::cos(angle), std::sin(angle));
        hand.frame([&](InputState& in) {
            in.setTouch(1, 175 - way.x, 100 - way.y);
            in.setTouch(2, 175 + way.x, 100 + way.y);
        });
        follow();
    }
    CHECK(rotation == doctest::Approx(glm::radians(90.0f)).epsilon(0.1));
    CHECK(scale == doctest::Approx(1.0f).epsilon(1e-3));

    hand.frame([](InputState& in) {
        in.endTouch(1);
        in.endTouch(2);
    });
    CHECK(hand.events.empty()); // Two fingers neither tap nor swipe
    hand.wait(kFrame);
    CHECK(hand.gestures.transform().fingers == 0);
}

TEST_CASE("Gestures: fingers on the controls of the game don't count") {
    InputState input;
    Gestures gestures;
    const auto onControls = [](const Touch& touch) { return touch.start.x < 50.0f; };
    input.beginFrame();
    input.setTouch(1, 10, 10);
    input.setTouch(2, 200, 200);
    gestures.update(input, kFrame, onControls);
    CHECK(gestures.transform().fingers == 1);
    input.beginFrame();
    input.setTouch(1, 300, 10); // It began there
    input.endTouch(2);
    gestures.update(input, kFrame, onControls);
    REQUIRE(gestures.events().size() == 1); // The other one can tap
    CHECK(gestures.events()[0].touch == 2);
    input.beginFrame();
    input.endTouch(1);
    gestures.update(input, kFrame, onControls);
    CHECK(gestures.events().empty());
    gestures.reset();
    CHECK(gestures.transform().fingers == 0);
}

TEST_CASE("MouseTouch: the left button is a finger, and a second one with Ctrl") {
    InputState input;
    MouseTouch mouse;
    const Vec2f screen{800.0f, 600.0f};
    input.beginFrame();
    input.setMousePosition(300, 200);
    mouse.update(input, screen);
    CHECK(input.touches().empty());
    input.beginFrame();
    input.setMouseButton(MouseButton::Left, true);
    mouse.update(input, screen);
    REQUIRE(input.touches().size() == 1);
    CHECK(input.touches()[0].began);
    CHECK(input.lastUsedDevice() == InputDevice::Touch);
    input.beginFrame();
    input.setMousePosition(310, 200);
    input.setKey(Key::LeftCtrl, true);
    mouse.update(input, screen);
    REQUIRE(input.touches().size() == 2);
    CHECK(input.touch(MouseTouch::kFirst)->delta.x == 10.0f);
    CHECK(input.touch(MouseTouch::kSecond)->position.x == 490.0f);
    CHECK(input.touch(MouseTouch::kSecond)->position.y == 400.0f);
    input.beginFrame();
    input.setMouseButton(MouseButton::Left, false);
    mouse.update(input, screen);
    CHECK((input.touches()[0].ended && input.touches()[1].ended));
    // Real fingers move the mouse, too: they don't get a double
    input.beginFrame();
    input.setTouch(5, 10, 10);
    input.setMouseButton(MouseButton::Left, true);
    mouse.update(input, screen);
    CHECK(input.touches().size() == 1);
}
