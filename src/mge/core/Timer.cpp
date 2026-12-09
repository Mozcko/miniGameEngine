#include <mge/core/Timer.h>

#include <algorithm>
#include <cmath>

namespace mge {

    int Timer::update(float dt) {
        if (dt < 0.0f || std::isnan(dt)) dt = 0.0f;
        if (m_finished) return 0;
        if (m_duration <= 0.0f) {
            if (!m_repeat) m_finished = true;
            return 1;
        }
        m_elapsed += dt;
        // Tolerance for float rounding: 0.1 + 0.1 is 0.19999..., which must still fire a 0.2 s timer
        const float tolerance = m_duration * 1e-5f;
        if (m_elapsed + tolerance < m_duration) return 0;
        if (!m_repeat) {
            m_elapsed = m_duration;
            m_finished = true;
            return 1;
        }
        // Repeating: count every whole period and keep the remainder (no drift)
        const float periods = std::floor((m_elapsed + tolerance) / m_duration);
        m_elapsed = std::max(m_elapsed - periods * m_duration, 0.0f);
        return static_cast<int>(periods);
    }

    float Timer::remaining() const {
        if (m_finished || m_duration <= 0.0f) return 0.0f;
        return std::max(m_duration - m_elapsed, 0.0f);
    }

    float Timer::progress() const {
        if (m_finished) return 1.0f;
        if (m_duration <= 0.0f) return 0.0f;
        return std::clamp(m_elapsed / m_duration, 0.0f, 1.0f);
    }

    void Cooldown::update(float dt) {
        if (dt < 0.0f || std::isnan(dt)) return;
        if (m_remaining > 0.0f) m_remaining = std::max(m_remaining - dt, 0.0f);
    }

    bool Cooldown::tryUse() {
        if (!ready()) return false;
        m_remaining = std::max(m_duration, 0.0f);
        return true;
    }

} // namespace mge
