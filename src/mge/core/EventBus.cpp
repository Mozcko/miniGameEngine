#include <mge/core/EventBus.h>

#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>

#include <algorithm>

namespace mge {
    bool EventBus::unsubscribe(SubscriptionId id) {
        for (auto& [type, channel] : m_channels) {
            std::vector<std::shared_ptr<Handler>>& handlers = channel.handlers;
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
        const auto it = m_channels.find(type);
        if (it == m_channels.end()) return;
        // Snapshot: handlers may (un)subscribe while we iterate; new ones see only later events
        ScratchVector<std::shared_ptr<Handler>> handlers;
        *handlers = it->second.handlers;
        for (const std::shared_ptr<Handler>& handler : *handlers) {
            if (handler->alive) handler->call(event);
        }
    }

    std::size_t EventBus::dispatch() {
        std::size_t delivered = 0;
        for (int round = 0; round < kMaxRounds && !m_queue.empty(); round++) {
            ScratchVector<Queued> batch;
            batch->swap(m_queue);
            for (Queued& queued : *batch) {
                deliver(queued.type, queued.box->get());
                queued.box->reset();
                m_channels[queued.type].spare.push_back(std::move(queued.box));
            }
            delivered += batch->size();
        }
        if (!m_queue.empty()) {
            MGE_LOG_WARN("EventBus", m_queue.size(), " events still queued after ", kMaxRounds,
                         " chained rounds; delivering them next dispatch");
        }
        return delivered;
    }

    void EventBus::clear() {
        for (auto& [type, channel] : m_channels) {
            for (const std::shared_ptr<Handler>& handler : channel.handlers) handler->alive = false;
        }
        m_channels.clear();
        m_queue.clear();
    }
}
