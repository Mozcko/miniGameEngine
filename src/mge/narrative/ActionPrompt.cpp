#include <mge/narrative/ActionPrompt.h>

#include <algorithm>

namespace mge::narrative {

    ActionPrompt::ActionPrompt() {
        using Desc = StateMachine<ActionPrompt>::StateDesc;
        m_idle = m_machine.addState("Idle");
        m_active = m_machine.addState("Active", Desc{[](ActionPrompt& p) { p.beginAttempt(); }, {}, {}});
        m_retrying =
            m_machine.addState("Retrying", Desc{[](ActionPrompt& p) {
                                                    p.m_retryTimer = Timer(p.m_desc.retryDelay);
                                                    p.m_outcome = PromptOutcome::Retry;
                                                },
                                                [](ActionPrompt& p, float dt) { p.m_retryTimer.update(dt); },
                                                {}});
        m_success = m_machine.addState(
            "Success", Desc{[](ActionPrompt& p) { p.m_outcome = PromptOutcome::Success; }, {}, {}});
        m_failed = m_machine.addState(
            "Failed", Desc{[](ActionPrompt& p) { p.m_outcome = PromptOutcome::Failed; }, {}, {}});
        m_machine.setInitial(m_idle);
        m_machine.addTransition(m_active, m_success, [](const ActionPrompt& p) { return p.m_won; });
        m_machine.addTransition(m_active, m_retrying,
                                [](const ActionPrompt& p) { return p.m_lost && p.m_attemptsLeft > 0; });
        m_machine.addTransition(m_active, m_failed, [](const ActionPrompt& p) { return p.m_lost; });
        m_machine.addTransition(m_retrying, m_active,
                                [](const ActionPrompt& p) { return p.m_retryTimer.finished(); });
        m_machine.start(*this);
    }

    void ActionPrompt::beginAttempt() {
        m_window = Timer(m_desc.windowSeconds);
        m_hold = m_mash = 0.0f;
        m_won = m_lost = false;
        ++m_attempt;
        m_outcome = PromptOutcome::Started;
    }

    void ActionPrompt::start(const ActionPromptDesc& desc) {
        m_desc = desc;
        m_attemptsLeft = std::max(desc.retries, 0);
        m_attempt = 0;
        m_machine.changeState(*this, m_active);
    }

    void ActionPrompt::cancel() {
        m_machine.changeState(*this, m_idle);
    }

    PromptOutcome ActionPrompt::update(float dt, const PromptInput& input) {
        m_outcome = PromptOutcome::None;
        if (active()) {
            switch (m_desc.kind) {
            case PromptKind::Press:
                if (input.pressed) m_won = true;
                break;
            case PromptKind::Hold:
                if (input.down) {
                    m_hold += dt;
                    if (m_hold >= m_desc.holdSeconds) m_won = true;
                } else if (m_hold > 0.0f) {
                    if (m_desc.releaseFails) m_lost = true;
                    m_hold = 0.0f;
                }
                break;
            case PromptKind::Mash:
                m_mash = std::max(0.0f, m_mash - m_desc.mashDecay * dt);
                if (input.pressed) m_mash += 1.0f;
                if (m_mash >= float(m_desc.mashCount)) m_won = true;
                break;
            }
            if (!m_won && m_window.update(dt) > 0) m_lost = true;
            if (m_lost && !m_won && m_attemptsLeft > 0) {
                // Decided here so the Retrying state sees the attempt already spent
                m_machine.update(*this, 0.0f);
                --m_attemptsLeft;
                return m_outcome;
            }
        }
        m_machine.update(*this, dt);
        return m_outcome;
    }

    float ActionPrompt::progress() const {
        if (succeeded()) return 1.0f;
        if (!active()) return 0.0f;
        switch (m_desc.kind) {
        case PromptKind::Press: return 0.0f;
        case PromptKind::Hold: return std::clamp(m_hold / std::max(m_desc.holdSeconds, 1e-4f), 0.0f, 1.0f);
        case PromptKind::Mash: return std::clamp(m_mash / float(std::max(m_desc.mashCount, 1)), 0.0f, 1.0f);
        }
        return 0.0f;
    }

    const char* ActionPrompt::stateName() const {
        return m_machine.current() >= 0 ? m_machine.name(m_machine.current()).c_str() : "";
    }

} // namespace mge::narrative
