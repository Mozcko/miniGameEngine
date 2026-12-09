#pragma once

// Small value types for "fire every 0.2 s", "dash ready again after 1 s" and "invulnerable for 0.5 s"
// (#228). Headless, no allocations; advance them with the frame or fixed-step dt.
namespace mge {

    // Counts down `duration` seconds. A repeating timer keeps the leftover time, so it stays in sync and
    // fires several times in one update when dt is larger than duration. duration <= 0 fires once per update.
    class Timer {
    public:
        Timer() = default;
        explicit Timer(float duration, bool repeat = false) : m_duration(duration), m_repeat(repeat) {}

        // Advances the timer; returns how many times it fired during this update (0 if not)
        int update(float dt);
        void reset() {
            m_elapsed = 0.0f;
            m_finished = false;
        }

        float duration() const { return m_duration; }
        void setDuration(float duration) { m_duration = duration; }
        bool repeat() const { return m_repeat; }
        float elapsed() const { return m_elapsed; }
        float remaining() const;
        float progress() const; // 0..1 towards the next fire (1 once a one-shot timer has finished)
        bool finished() const { return m_finished; } // One-shot timers only

    private:
        float m_duration = 0.0f;
        bool m_repeat = false;
        float m_elapsed = 0.0f;
        bool m_finished = false;
    };

    // Ready to use at start; tryUse() starts the cooldown. duration <= 0 is always ready.
    class Cooldown {
    public:
        Cooldown() = default;
        explicit Cooldown(float duration) : m_duration(duration) {}

        void update(float dt);
        bool ready() const { return m_remaining <= 0.0f; }
        // If ready, starts the cooldown and returns true; otherwise returns false and changes nothing
        bool tryUse();
        void reset() { m_remaining = 0.0f; } // Ready immediately

        float duration() const { return m_duration; }
        void setDuration(float duration) { m_duration = duration; }
        float remaining() const { return m_remaining > 0.0f ? m_remaining : 0.0f; }

    private:
        float m_duration = 0.0f;
        float m_remaining = 0.0f;
    };

} // namespace mge
