#include <mge/core/Tween.h>

namespace mge {
    void Tweens::update(float scaledDt, float unscaledDt) {
        m_updating = true;
        for (Entry& entry : m_entries) {
            if (entry.cancelled) continue;
            const float dt = entry.channel == TimeChannel::Scaled ? scaledDt : unscaledDt;
            if (!entry.step(dt)) entry.cancelled = true; // Finished
        }
        m_updating = false;
        m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                       [](const Entry& entry) { return entry.cancelled; }),
                        m_entries.end());
        for (Entry& entry : m_pending) m_entries.push_back(std::move(entry));
        m_pending.clear();
    }

    bool Tweens::cancel(TweenId id) {
        for (std::vector<Entry>* list : {&m_entries, &m_pending}) {
            for (Entry& entry : *list) {
                if (entry.id != id || entry.cancelled) continue;
                entry.cancelled = true;
                if (!m_updating) {
                    list->erase(std::remove_if(list->begin(), list->end(),
                                               [](const Entry& e) { return e.cancelled; }),
                                list->end());
                }
                return true;
            }
        }
        return false;
    }

    bool Tweens::isActive(TweenId id) const {
        for (const std::vector<Entry>* list : {&m_entries, &m_pending}) {
            for (const Entry& entry : *list) {
                if (entry.id == id) return !entry.cancelled;
            }
        }
        return false;
    }

    void Tweens::clear() {
        if (m_updating) {
            for (Entry& entry : m_entries) entry.cancelled = true;
            m_pending.clear();
            return;
        }
        m_entries.clear();
        m_pending.clear();
    }

    std::size_t Tweens::count() const {
        std::size_t count = 0;
        for (const std::vector<Entry>* list : {&m_entries, &m_pending}) {
            for (const Entry& entry : *list) count += entry.cancelled ? 0 : 1;
        }
        return count;
    }
}
