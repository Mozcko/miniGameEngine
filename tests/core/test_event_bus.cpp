#include <doctest/doctest.h>
#include <mge/core/EventBus.h>

#include <string>
#include <vector>

using namespace mge;

namespace {
    struct Damage {
        int amount = 0;
    };
    struct Died {
        std::string who;
    };
}

TEST_CASE("EventBus: emit queues, dispatch delivers in emission and subscription order") {
    EventBus bus;
    std::vector<std::string> log;
    bus.subscribe<Damage>([&](const Damage& e) { log.push_back("A" + std::to_string(e.amount)); });
    bus.subscribe<Died>([&](const Died& e) { log.push_back("died " + e.who); });
    bus.subscribe<Damage>([&](const Damage& e) { log.push_back("B" + std::to_string(e.amount)); });

    bus.emit(Damage{1});
    bus.emit(Died{"orc"});
    bus.emit(Damage{2});
    CHECK(log.empty());
    CHECK(bus.pending() == 3);
    CHECK(bus.dispatch() == 3);
    CHECK(log == std::vector<std::string>{"A1", "B1", "died orc", "A2", "B2"});
    CHECK(bus.pending() == 0);
}

TEST_CASE("EventBus: publish is immediate, unsubscribe stops delivery") {
    EventBus bus;
    int total = 0;
    const SubscriptionId id = bus.subscribe<Damage>([&](const Damage& e) { total += e.amount; });
    bus.publish(Damage{5});
    CHECK(total == 5);
    CHECK(bus.subscriberCount<Damage>() == 1);
    CHECK(bus.unsubscribe(id));
    CHECK_FALSE(bus.unsubscribe(id));
    bus.publish(Damage{5});
    CHECK(total == 5);
    CHECK(bus.subscriberCount<Died>() == 0);
}

TEST_CASE("EventBus: chained events resolve in the same dispatch, runaway chains are capped") {
    EventBus bus;
    std::vector<std::string> log;
    bus.subscribe<Damage>([&](const Damage& e) {
        log.push_back("damage");
        if (e.amount >= 10) bus.emit(Died{"boss"});
    });
    bus.subscribe<Died>([&](const Died& e) { log.push_back("died " + e.who); });
    bus.emit(Damage{10});
    CHECK(bus.dispatch() == 2);
    CHECK(log == std::vector<std::string>{"damage", "died boss"});

    int echoes = 0;
    bus.subscribe<int>([&](const int&) {
        echoes++;
        bus.emit(0); // Re-emits forever
    });
    bus.emit(0);
    CHECK(bus.dispatch() == static_cast<std::size_t>(EventBus::kMaxRounds));
    CHECK(echoes == EventBus::kMaxRounds);
    CHECK(bus.pending() == 1); // Waits for the next dispatch
}

TEST_CASE("EventBus: handlers may subscribe and unsubscribe while dispatching") {
    EventBus bus;
    std::vector<std::string> log;
    SubscriptionId second = kInvalidSubscription;
    bus.subscribe<Damage>([&](const Damage&) {
        log.push_back("first");
        bus.unsubscribe(second); // Removed before its turn: not called
        bus.subscribe<Damage>([&](const Damage&) { log.push_back("late"); });
    });
    second = bus.subscribe<Damage>([&](const Damage&) { log.push_back("second"); });
    bus.publish(Damage{});
    CHECK(log == std::vector<std::string>{"first"});
    log.clear();
    bus.clear();
    bus.publish(Damage{});
    CHECK(log.empty());
}
