#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

// Typed event bus (#220): decoupled gameplay events ("enemy died", "coin collected") without the
// systems knowing each other. Headless, main thread only.
//
//   struct DamageEvent { mge::Entity target; int amount; };
//   auto id = app.events().subscribe<DamageEvent>([&](const DamageEvent& e) { ... });
//   app.events().emit(DamageEvent{enemy, 3});   // queued
//
// emit() queues the event; dispatch() delivers the queue in emission order, each event to its
// subscribers in subscription order (deterministic). Application calls dispatch() once per frame, after
// onUpdate and before the Render phase. Events emitted by a handler are delivered in the same dispatch,
// after the current ones (up to kMaxRounds chained rounds; the rest wait for the next dispatch).
// publish() delivers immediately. Subscribing or unsubscribing inside a handler is safe.
namespace mge {

    using SubscriptionId = std::uint64_t;
    inline constexpr SubscriptionId kInvalidSubscription = 0;

    class EventBus {
    public:
        static constexpr int kMaxRounds = 8;

        template <typename E> SubscriptionId subscribe(std::function<void(const E&)> handler) {
            auto entry = std::make_shared<Handler>();
            entry->id = ++m_nextId;
            entry->call = [handler = std::move(handler)](const void* event) {
                handler(*static_cast<const E*>(event));
            };
            m_handlers[typeKey<E>()].push_back(entry);
            return entry->id;
        }

        bool unsubscribe(SubscriptionId id);

        // Queues an event for the next dispatch()
        template <typename E> void emit(E event) {
            Queued queued;
            queued.type = typeKey<E>();
            queued.event = std::make_shared<E>(std::move(event));
            m_queue.push_back(std::move(queued));
        }

        // Delivers an event right now (bypasses the queue)
        template <typename E> void publish(const E& event) { deliver(typeKey<E>(), &event); }

        // Delivers the queued events; returns how many were delivered
        std::size_t dispatch();

        std::size_t pending() const { return m_queue.size(); }
        template <typename E> std::size_t subscriberCount() const {
            const auto it = m_handlers.find(typeKey<E>());
            return it == m_handlers.end() ? 0 : it->second.size();
        }
        // Drops the queue and every subscription
        void clear();

    private:
        using TypeKey = const void*;
        template <typename E> static TypeKey typeKey() {
            static const char kKey = 0;
            return &kKey;
        }

        struct Handler {
            SubscriptionId id = kInvalidSubscription;
            std::function<void(const void*)> call;
            bool alive = true;
        };
        struct Queued {
            TypeKey type = nullptr;
            std::shared_ptr<const void> event;
        };

        void deliver(TypeKey type, const void* event);

        std::unordered_map<TypeKey, std::vector<std::shared_ptr<Handler>>> m_handlers;
        std::vector<Queued> m_queue;
        SubscriptionId m_nextId = kInvalidSubscription;
    };
}
