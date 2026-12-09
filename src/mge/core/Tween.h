#pragma once

#include <mge/core/math/Easing.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

// Tweens (#220): animate a value from A to B over time with an easing curve, a delay, loops and yoyo.
// Headless; T needs `a + (b - a) * float` (float, glm vectors and colours).
//
//   mge::Tween<float> fade(0.0f, 1.0f, 0.3f, mge::ease::Ease::OutCubic);
//   fade.update(dt); alpha = fade.value();
//
// Or let app.tweens() drive it and write the value somewhere each update:
//   app.tweens().play(mge::Tween<glm::vec2>(from, to, 0.5f, mge::ease::Ease::OutBack),
//                     [this](const glm::vec2& p) { m_panelPos = p; }, mge::TimeChannel::Unscaled);
namespace mge {

    enum class TweenLoop : std::uint8_t {
        Restart, // Every play goes from -> to
        Yoyo     // Odd plays go back to -> from
    };

    template <typename T> class Tween {
    public:
        Tween() = default;
        Tween(T from, T to, float duration, ease::Ease curve = ease::Ease::Linear)
            : m_from(from), m_to(to), m_value(from), m_duration(duration), m_ease(curve) {}

        // Seconds before the first play starts (the value stays at `from`)
        Tween& setDelay(float seconds) {
            m_delay = std::max(seconds, 0.0f);
            return *this;
        }
        // Total number of plays (1 = once); < 0 = forever
        Tween& setLoops(int plays, TweenLoop mode = TweenLoop::Restart) {
            m_plays = plays;
            m_loopMode = mode;
            return *this;
        }
        // Called once, from update(), when the last play ends (never for endless tweens)
        Tween& onComplete(std::function<void()> callback) {
            m_onComplete = std::move(callback);
            return *this;
        }

        // Advances the tween; returns true while it is still running
        bool update(float dt) {
            if (m_finished) return false;
            m_elapsed += std::max(dt, 0.0f);
            const float local = m_elapsed - m_delay;
            if (local < 0.0f) {
                m_value = m_from;
                return true;
            }
            const int play = m_duration > 0.0f ? static_cast<int>(std::floor(local / m_duration)) : m_plays;
            if (m_duration <= 0.0f || (m_plays >= 0 && play >= m_plays)) {
                // Last play done: end exactly on its final value
                const bool backwards = m_loopMode == TweenLoop::Yoyo && m_plays > 0 && (m_plays - 1) % 2 == 1;
                m_progress = 1.0f;
                m_value = sample(backwards ? 0.0f : 1.0f);
                m_finished = true;
                if (m_onComplete) m_onComplete();
                return false;
            }
            m_progress = std::clamp((local - static_cast<float>(play) * m_duration) / m_duration, 0.0f, 1.0f);
            const bool backwards = m_loopMode == TweenLoop::Yoyo && play % 2 == 1;
            m_value = sample(backwards ? 1.0f - m_progress : m_progress);
            return true;
        }

        void restart() {
            m_elapsed = 0.0f;
            m_progress = 0.0f;
            m_finished = false;
            m_value = m_from;
        }

        const T& value() const { return m_value; }
        bool finished() const { return m_finished; }
        float progress() const { return m_progress; } // 0..1 inside the current play, before easing
        float duration() const { return m_duration; }
        const T& from() const { return m_from; }
        const T& to() const { return m_to; }

    private:
        T sample(float t) const { return m_from + (m_to - m_from) * ease::apply(m_ease, t); }

        T m_from{};
        T m_to{};
        T m_value{};
        float m_duration = 0.0f;
        ease::Ease m_ease = ease::Ease::Linear;
        float m_delay = 0.0f;
        int m_plays = 1;
        TweenLoop m_loopMode = TweenLoop::Restart;
        std::function<void()> m_onComplete;
        float m_elapsed = 0.0f;
        float m_progress = 0.0f;
        bool m_finished = false;
    };

    // Which clock drives a tween: Scaled stops with time().setTimeScale(0) (gameplay), Unscaled keeps
    // running (pause menus, UI)
    enum class TimeChannel : std::uint8_t {
        Scaled,
        Unscaled
    };

    namespace detail {
        // Keeps `apply` out of template argument deduction, so lambdas convert to std::function
        template <typename T> struct NonDeduced {
            using Type = T;
        };
    }

    using TweenId = std::uint32_t;
    inline constexpr TweenId kInvalidTween = 0;

    // Runs many tweens and applies their values through callbacks. Order is the order of play()
    // (deterministic). Tweens started or cancelled from inside a callback take effect safely: new ones start
    // next update.
    class Tweens {
    public:
        template <typename T>
        TweenId play(Tween<T> tween,
                     typename detail::NonDeduced<std::function<void(const T&)>>::Type apply = {},
                     TimeChannel channel = TimeChannel::Scaled) {
            Entry entry;
            entry.id = ++m_nextId;
            entry.channel = channel;
            entry.step = [tween = std::move(tween), apply = std::move(apply)](float dt) mutable {
                const bool running = tween.update(dt);
                if (apply) apply(tween.value());
                return running;
            };
            (m_updating ? m_pending : m_entries).push_back(std::move(entry));
            return m_nextId;
        }

        // Advances every tween by the delta of its channel and removes the finished ones
        void update(float scaledDt, float unscaledDt);

        bool cancel(TweenId id);
        bool isActive(TweenId id) const;
        void clear();
        std::size_t count() const;

    private:
        struct Entry {
            TweenId id = kInvalidTween;
            TimeChannel channel = TimeChannel::Scaled;
            std::function<bool(float)> step;
            bool cancelled = false;
        };

        std::vector<Entry> m_entries;
        std::vector<Entry> m_pending; // Added during update()
        TweenId m_nextId = kInvalidTween;
        bool m_updating = false;
    };

    // Hit-stop (#220): freeze or slow gameplay for a few frames on impact. Drive it with unscaled time and
    // feed the result into the time scale:
    //   app.time().setTimeScale(m_hitStop.update(app.time().unscaledDelta()));
    class HitStop {
    public:
        // Slows time to `scale` (0 = freeze) for `seconds` of real time; overlapping triggers keep the
        // longest remaining stop and the strongest scale
        void trigger(float seconds, float scale = 0.0f) {
            if (seconds <= 0.0f) return;
            const float clamped = std::max(scale, 0.0f);
            m_scale = active() ? std::min(m_scale, clamped) : clamped;
            m_remaining = std::max(m_remaining, seconds);
        }
        // Returns the time scale to use this frame (`normalScale` when no stop is active)
        float update(float unscaledDt, float normalScale = 1.0f) {
            if (!active()) return normalScale;
            const float scale = m_scale;
            m_remaining -= unscaledDt;
            if (m_remaining <= 0.0f) m_remaining = 0.0f;
            return scale;
        }
        bool active() const { return m_remaining > 0.0f; }
        float remaining() const { return m_remaining; }
        void cancel() { m_remaining = 0.0f; }

    private:
        float m_remaining = 0.0f;
        float m_scale = 1.0f;
    };
}
