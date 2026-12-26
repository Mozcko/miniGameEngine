#pragma once

#include <mge/core/Input.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Gestures of the fingers on the screen (#536), from InputState::touches().
//
//     m_gestures.update(input, dt, [&](const Touch& touch) { return m_ui.wantsTouch(touch); });
//     for (const Gesture& gesture : m_gestures.events())
//         if (gesture.type == GestureType::Swipe) turn(gesture.direction());
//     camera.zoom *= m_gestures.transform().scale;
namespace mge {

    enum class GestureType : std::uint8_t {
        Tap,       // Down and up in the same place. taps: 2 for a double tap
        LongPress, // Still down in the same place; told once, while it is down
        Swipe      // A quick movement, told when the finger is lifted
    };

    struct Gesture {
        GestureType type = GestureType::Tap;
        std::uint64_t touch = 0; // Its id
        Vec2f position;          // Where it ended
        Vec2f start;
        float seconds = 0.0f; // How long it was down
        int taps = 0;         // 1, 2 for a double tap…; the first one was told as a tap, too

        // Of a swipe: {1, 0} right, {-1, 0} left, {0, 1} down, {0, -1} up
        Vec2f direction() const;
        Vec2f velocity() const; // Pixels per second, on average
    };

    // What the fingers that are down did this frame, to move, zoom and turn something with them
    struct TouchTransform {
        int fingers = 0;
        Vec2f center;          // Between them: zoom and turn around it
        Vec2f pan;             // Pixels
        float scale = 1.0f;    // Pinch: multiply the zoom by it
        float rotation = 0.0f; // Radians, clockwise
    };

    // Pixels as in Touch: on a phone, a finger covers about 40
    struct GestureSettings {
        float slop = 10.0f;         // A finger that moved less than this is still
        float rotationSlop = 0.12f; // Radians, before two fingers turn: a pinch always turns a bit
        float tapSeconds = 0.3f;    // Longer isn't a tap
        float doubleTapSeconds = 0.3f;
        float doubleTapDistance = 40.0f;
        float longPressSeconds = 0.5f;
        float swipeDistance = 50.0f;
        float swipeSeconds = 0.5f; // Longer is dragging
    };

    class Gestures {
    public:
        GestureSettings settings;

        // Once per frame, with the real time (Time::unscaledDelta). ignore: fingers that aren't for the game,
        // like those on the buttons of the UI; asked in the frame where they begin.
        void update(const InputState& input, float dt, const std::function<bool(const Touch&)>& ignore = {});
        const std::vector<Gesture>& events() const { return m_events; } // Of this frame
        const TouchTransform& transform() const { return m_transform; }
        void reset();

    private:
        struct Finger {
            std::uint64_t id = 0;
            float seconds = 0.0f;
            bool ignored = false;
            bool still = true;    // Never left its place
            bool alone = true;    // Never with another one: two fingers don't tap or swipe
            bool pressed = false; // Its long press was told
        };
        void follow(const Touch& touch, Finger& finger);
        void updateTransform(const std::vector<const Touch*>& touches);

        std::vector<Finger> m_fingers;
        std::vector<const Touch*> m_active; // Only during update()
        std::vector<Gesture> m_events;
        TouchTransform m_transform;
        double m_seconds = 0.0;
        double m_lastTapAt = -1e9;
        Vec2f m_lastTap;
        int m_taps = 0;
        // Of the fingers that are down now, since there are that many
        std::uint64_t m_pair[2] = {0, 0};
        int m_fingersDown = 0;
        float m_stretch = 0.0f; // Pixels that they moved apart
        float m_turn = 0.0f;
        bool m_scaling = false;
        bool m_turning = false;
    };

    // Touches made with the mouse, to try a game for phones at the desk: the left button is a finger and,
    // with Ctrl held, there is a second one on the other side of the middle of the screen, to pinch and turn.
    // PlatformModule does it with MGE_MOUSE_TOUCH=1 or setMouseTouch(true).
    class MouseTouch {
    public:
        static constexpr std::uint64_t kFirst = 0xFFFFFFFF00000001ULL; // Ids
        static constexpr std::uint64_t kSecond = 0xFFFFFFFF00000002ULL;

        void update(InputState& input, const Vec2f& screen);

    private:
        bool m_first = false;
        bool m_second = false;
    };

} // namespace mge
