#pragma once

#include <mge/core/Timer.h>
#include <mge/core/ai/StateMachine.h>

#include <cstdint>
#include <string>

namespace mge::narrative {

    enum class PromptKind : std::uint8_t {
        Press, // One press inside the window
        Hold,  // Hold for holdSeconds inside the window (releasing resets, or fails with releaseFails)
        Mash   // mashCount presses inside the window; the meter drains by mashDecay per second
    };

    struct ActionPromptDesc {
        std::string id;
        PromptKind kind = PromptKind::Press;
        float windowSeconds = 2.0f; // Time limit
        float holdSeconds = 1.0f;
        bool releaseFails = false;
        int mashCount = 8;
        float mashDecay = 0.0f; // Presses lost per second
        int retries = 0;        // Extra attempts after a failure
        float retryDelay = 0.5f;
    };

    // What the player does this step: `pressed` = went down this step, `down` = held
    struct PromptInput {
        bool pressed = false;
        bool down = false;
    };

    enum class PromptOutcome : std::uint8_t {
        None,    // Nothing changed this step
        Started, // A prompt (or a retry) became active
        Success,
        Retry, // Failed with attempts left: active again after retryDelay
        Failed // Failed for good
    };

    // A rare contextual QTE (#412) on core's StateMachine + Timer: Idle → Active → Success / Failed, with
    // Retrying in between. Deterministic: drive it from the Fixed phase (or a ManualClock) with dt and input.
    class ActionPrompt {
    public:
        ActionPrompt();

        void start(const ActionPromptDesc& desc);
        void cancel(); // Back to Idle without an outcome
        PromptOutcome update(float dt, const PromptInput& input);

        bool active() const { return m_machine.current() == m_active; }
        bool idle() const { return m_machine.current() == m_idle; }
        bool succeeded() const { return m_machine.current() == m_success; }
        bool failed() const { return m_machine.current() == m_failed; }
        bool retrying() const { return m_machine.current() == m_retrying; }
        // Hold/mash meter or press 0..1 (UI)
        float progress() const;
        float timeRemaining() const { return active() ? m_window.remaining() : 0.0f; }
        int attemptsLeft() const { return m_attemptsLeft; }
        int attempt() const { return m_attempt; } // 1 for the first
        const ActionPromptDesc& desc() const { return m_desc; }
        const char* stateName() const;

    private:
        void beginAttempt();

        StateMachine<ActionPrompt> m_machine;
        int m_idle = -1, m_active = -1, m_retrying = -1, m_success = -1, m_failed = -1;
        ActionPromptDesc m_desc;
        Timer m_window;
        Timer m_retryTimer;
        float m_hold = 0.0f;
        float m_mash = 0.0f;
        int m_attemptsLeft = 0;
        int m_attempt = 0;
        bool m_won = false;
        bool m_lost = false;
        PromptOutcome m_outcome = PromptOutcome::None;
    };

} // namespace mge::narrative
