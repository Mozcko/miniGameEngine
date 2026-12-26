#include <mge/core/Touch.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        Vec2f operator-(const Vec2f& a, const Vec2f& b) {
            return {a.x - b.x, a.y - b.y};
        }
        float length(const Vec2f& v) {
            return std::hypot(v.x, v.y);
        }
        // From a to b, in [-pi, pi]. With y pointing down, positive is clockwise.
        float angleBetween(const Vec2f& a, const Vec2f& b) {
            return std::atan2(a.x * b.y - a.y * b.x, a.x * b.x + a.y * b.y);
        }
    } // namespace

    Vec2f Gesture::direction() const {
        const Vec2f way = position - start;
        if (std::abs(way.x) >= std::abs(way.y)) return {way.x < 0.0f ? -1.0f : 1.0f, 0.0f};
        return {0.0f, way.y < 0.0f ? -1.0f : 1.0f};
    }

    Vec2f Gesture::velocity() const {
        const Vec2f way = position - start;
        const float time = std::max(seconds, 1.0f / 240.0f);
        return {way.x / time, way.y / time};
    }

    void Gestures::reset() {
        const GestureSettings kept = settings;
        *this = {};
        settings = kept;
    }

    void Gestures::update(const InputState& input, float dt,
                          const std::function<bool(const Touch&)>& ignore) {
        m_events.clear();
        m_active.clear();
        m_seconds += dt;
        for (Finger& finger : m_fingers) finger.seconds += dt;

        // In order: a finger may have been lifted and be back with the same id
        for (const Touch& touch : input.touches()) {
            const auto known = [&] {
                return std::find_if(m_fingers.begin(), m_fingers.end(),
                                    [&](const Finger& finger) { return finger.id == touch.id; });
            };
            if (touch.began) {
                if (known() != m_fingers.end()) m_fingers.erase(known());
                Finger finger;
                finger.id = touch.id;
                finger.ignored = ignore && ignore(touch);
                m_fingers.push_back(finger);
                const auto counts = std::count_if(m_fingers.begin(), m_fingers.end(),
                                                  [](const Finger& other) { return !other.ignored; });
                if (counts > 1)
                    for (Finger& other : m_fingers) other.alone = false;
            }
            const auto finger = known();
            if (finger == m_fingers.end()) continue; // It began before the first update()
            if (!finger->ignored) {
                follow(touch, *finger);
                m_active.push_back(&touch);
            }
            if (touch.ended) m_fingers.erase(finger);
        }
        updateTransform(m_active);

        // Lifted in a frame without update()
        m_fingers.erase(
            std::remove_if(m_fingers.begin(), m_fingers.end(),
                           [&](const Finger& finger) { return input.touch(finger.id) == nullptr; }),
            m_fingers.end());
    }

    void Gestures::follow(const Touch& touch, Finger& finger) {
        const float distance = length(touch.position - touch.start);
        if (distance > settings.slop) finger.still = false;
        if (!finger.alone || touch.cancelled) return;

        Gesture gesture;
        gesture.touch = touch.id;
        gesture.position = touch.position;
        gesture.start = touch.start;
        gesture.seconds = finger.seconds;
        if (!touch.ended) {
            if (!finger.still || finger.pressed || finger.seconds < settings.longPressSeconds) return;
            finger.pressed = true;
            gesture.type = GestureType::LongPress;
        } else if (finger.still && finger.seconds <= settings.tapSeconds) {
            gesture.type = GestureType::Tap;
            const double since = m_seconds - static_cast<double>(finger.seconds) - m_lastTapAt;
            const bool again = since <= static_cast<double>(settings.doubleTapSeconds) &&
                               length(touch.position - m_lastTap) <= settings.doubleTapDistance;
            m_taps = again ? m_taps + 1 : 1;
            m_lastTapAt = m_seconds;
            m_lastTap = touch.position;
            gesture.taps = m_taps;
        } else if (distance >= settings.swipeDistance && finger.seconds <= settings.swipeSeconds) {
            gesture.type = GestureType::Swipe;
        } else {
            return;
        }
        m_events.push_back(gesture);
    }

    void Gestures::updateTransform(const std::vector<const Touch*>& touches) {
        m_transform = {};
        const int fingers = static_cast<int>(touches.size());
        std::uint64_t pair[2] = {fingers > 0 ? touches[0]->id : 0, fingers > 1 ? touches[1]->id : 0};
        if (fingers != m_fingersDown || pair[0] != m_pair[0] || pair[1] != m_pair[1]) {
            m_fingersDown = fingers;
            m_pair[0] = pair[0];
            m_pair[1] = pair[1];
            m_stretch = m_turn = 0.0f;
            m_scaling = m_turning = false;
        }
        if (fingers == 0) return;

        m_transform.fingers = fingers;
        for (const Touch* touch : touches) {
            m_transform.center.x += touch->position.x / static_cast<float>(fingers);
            m_transform.center.y += touch->position.y / static_cast<float>(fingers);
            m_transform.pan.x += touch->delta.x / static_cast<float>(fingers);
            m_transform.pan.y += touch->delta.y / static_cast<float>(fingers);
        }
        if (fingers == 1) {
            // A finger that is still may be a tap
            const Finger* finger = nullptr;
            for (const Finger& other : m_fingers)
                if (other.id == pair[0]) finger = &other;
            const Touch& touch = *touches[0];
            const bool still = finger ? finger->still : length(touch.position - touch.start) <= settings.slop;
            if (still) m_transform.pan = {};
            return;
        }
        const Touch& a = *touches[0];
        const Touch& b = *touches[1];
        const Vec2f now = b.position - a.position;
        const Vec2f before = (b.position - b.delta) - (a.position - a.delta);
        const float distance = std::max(length(now), 1.0f);
        const float distanceBefore = std::max(length(before), 1.0f);
        const float turn = angleBetween(before, now);
        m_stretch += distance - distanceBefore;
        m_turn += turn;
        if (std::abs(m_stretch) > settings.slop) m_scaling = true;
        if (std::abs(m_turn) > settings.rotationSlop) m_turning = true;
        if (m_scaling) m_transform.scale = distance / distanceBefore;
        if (m_turning) m_transform.rotation = turn;
    }

    void MouseTouch::update(InputState& input, const Vec2f& screen) {
        for (const Touch& touch : input.touches())
            if (touch.id != kFirst && touch.id != kSecond) return; // Real ones move the mouse, too
        const bool first = input.isDown(MouseButton::Left);
        const bool second = first && (input.isDown(Key::LeftCtrl) || input.isDown(Key::RightCtrl));
        const Vec2f mouse = input.mousePosition();
        if (first)
            input.setTouch(kFirst, mouse.x, mouse.y);
        else if (m_first)
            input.endTouch(kFirst);
        if (second)
            input.setTouch(kSecond, screen.x - mouse.x, screen.y - mouse.y);
        else if (m_second)
            input.endTouch(kSecond);
        m_first = first;
        m_second = second;
    }

} // namespace mge
