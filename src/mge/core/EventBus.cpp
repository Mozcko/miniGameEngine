#include <mge/core/EventBus.h>

#include <mge/core/Log.h>

#include <algorithm>

namespace mge {
    bool EventBus::unsubscribe(SubscriptionId id) {
        for (auto& [type, handlers] : m_handlers) {
            for (auto it = handlers.begin(); it != handlers.end(); ++it) {
                if ((*it)->id != id) continue;
                (*it)->alive = false; // A dispatch in progress may still hold it
                handlers.erase(it);
                return true;
            }
        }
        return false;
    }

    void EventBus::deliver(TypeKey type, const void* event) {
        const auto it = m_handlers.find(type);
        if (it == m_handlers.end()) return;
        // Snapshot: handlers may (un)subscribe while we iterate; new ones see only later events
        const std::vector<std::shared_ptr<Handler>> handlers = it->second;
        for (const std::shared_ptr<Handler>& handler : handlers) {
            if (handler->alive) handler->call(event);
        }
    }

    std::size_t EventBus::dispatch() {
        std::size_t delivered = 0;
        for (int round = 0; round < kMaxRounds && !m_queue.empty(); round++) {
            std::vector<Queued> batch;
            batch.swap(m_queue);
            for (const Queued& queued : batch) deliver(queued.type, queued.event.get());
            delivered += batch.size();
        }
        if (!m_queue.empty()) {
            MGE_LOG_WARN("EventBus", m_queue.size(), " events still queued after ", kMaxRounds,
                         " chained rounds; delivering them next dispatch");
        }
        return delivered;
    }

    void EventBus::clear() {
        for (auto& [type, handlers] : m_handlers) {
            for (const std::shared_ptr<Handler>& handler : handlers) handler->alive = false;
        }
        m_handlers.clear();
        m_queue.clear();
    }
}
