#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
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
            m_channels[typeKey<E>()].handlers.push_back(entry);
            return entry->id;
        }

        bool unsubscribe(SubscriptionId id);

        // Queues an event for the next dispatch()
        template <typename E> void emit(E event) {
            Channel& channel = m_channels[typeKey<E>()];
            std::unique_ptr<Box> box;
            if (channel.spare.empty()) {
                box = std::make_unique<BoxOf<E>>();
            } else {
                box = std::move(channel.spare.back());
                channel.spare.pop_back();
            }
            static_cast<BoxOf<E>&>(*box).event.emplace(std::move(event));
            m_queue.push_back({typeKey<E>(), std::move(box)});
        }

        // Delivers an event right now (bypasses the queue)
        template <typename E> void publish(const E& event) { deliver(typeKey<E>(), &event); }

        // Delivers the queued events; returns how many were delivered
        std::size_t dispatch();

        std::size_t pending() const { return m_queue.size(); }
        template <typename E> std::size_t subscriberCount() const {
            const auto it = m_channels.find(typeKey<E>());
            return it == m_channels.end() ? 0 : it->second.handlers.size();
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
        // A queued event. Its box is used again once delivered, so emitting doesn't allocate every frame
        struct Box {
            virtual ~Box() = default;
            virtual const void* get() const = 0;
            virtual void reset() = 0;
        };
        template <typename E> struct BoxOf final : Box {
            std::optional<E> event;
            const void* get() const override { return &*event; }
            void reset() override { event.reset(); }
        };
        struct Queued {
            TypeKey type = nullptr;
            std::unique_ptr<Box> box;
        };
        // Per event type
        struct Channel {
            std::vector<std::shared_ptr<Handler>> handlers;
            std::vector<std::unique_ptr<Box>> spare;
        };

        void deliver(TypeKey type, const void* event);

        std::unordered_map<TypeKey, Channel> m_channels;
        std::vector<Queued> m_queue;
        SubscriptionId m_nextId = kInvalidSubscription;
    };
}
