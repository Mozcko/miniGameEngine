#include <mge/core/Sequence.h>

#include <algorithm>
#include <utility>

namespace mge {
    Sequence& Sequence::wait(float seconds) {
        Step step;
        step.kind = Kind::Wait;
        step.duration = std::max(seconds, 0.0f);
        m_steps.push_back(std::move(step));
        return *this;
    }

    Sequence& Sequence::call(std::function<void()> fn) {
        Step step;
        step.kind = Kind::Call;
        step.call = std::move(fn);
        m_steps.push_back(std::move(step));
        return *this;
    }

    Sequence& Sequence::waitUntil(std::function<bool()> condition) {
        Step step;
        step.kind = Kind::WaitUntil;
        step.condition = std::move(condition);
        m_steps.push_back(std::move(step));
        return *this;
    }

    Sequence& Sequence::during(float seconds, std::function<void(float t)> fn) {
        Step step;
        step.kind = Kind::During;
        step.duration = std::max(seconds, 0.0f);
        step.during = std::move(fn);
        m_steps.push_back(std::move(step));
        return *this;
    }

    Sequence& Sequence::step(std::function<bool(float dt)> fn) {
        Step step;
        step.kind = Kind::Custom;
        step.custom = std::move(fn);
        m_steps.push_back(std::move(step));
        return *this;
    }

    void Sequence::restart() {
        m_index = 0;
        m_stepTime = 0.0f;
    }

    void Sequence::next() {
        m_index++;
        m_stepTime = 0.0f;
    }

    bool Sequence::update(float dt) {
        float remaining = std::max(dt, 0.0f);
        // A looping sequence may wrap several times in one large update, but a pass that used no time
        // (only instant steps) would spin forever: then wrap once per update
        float remainingAtPassStart = (m_index == 0 && m_stepTime == 0.0f) ? remaining : -1.0f;
        while (true) {
            if (m_index >= m_steps.size()) {
                if (!m_loop || m_steps.empty()) return false;
                if (remaining == remainingAtPassStart) return true;
                remainingAtPassStart = remaining;
                m_index = 0;
                m_stepTime = 0.0f;
            }
            Step& current = m_steps[m_index];
            switch (current.kind) {
            case Kind::Call:
                if (current.call) current.call();
                next();
                break;
            case Kind::WaitUntil:
                if (current.condition && !current.condition()) return true;
                next();
                break;
            case Kind::Wait:
            case Kind::During: {
                const float needed = current.duration - m_stepTime;
                if (remaining < needed) {
                    m_stepTime += remaining;
                    if (current.kind == Kind::During && current.during)
                        current.during(current.duration > 0.0f ? m_stepTime / current.duration : 1.0f);
                    return true;
                }
                remaining -= needed;
                if (current.kind == Kind::During && current.during) current.during(1.0f);
                next();
                break;
            }
            case Kind::Custom:
                if (current.custom && !current.custom(remaining)) return true;
                remaining = 0.0f; // The custom step used this update's time
                next();
                break;
            }
        }
    }
}
