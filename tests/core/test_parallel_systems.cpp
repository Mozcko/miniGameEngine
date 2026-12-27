#include "../Threads.h"
#include "ThreadChecks.h"

#include <doctest/doctest.h>
#include <mge/core/Allocations.h>
#include <mge/core/Application.h>
#include <mge/core/Jobs.h>
#include <mge/core/Log.h>
#include <mge/core/Profiler.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace mge;

namespace {
    template <int N> struct Number {
        int value = 0;
    };
    using A = Number<0>;
    using B = Number<1>;
    using C = Number<2>;

    constexpr float kDt = 1.0f / 60.0f;

    // Systems that note how many of them run at once
    class Overlap {
    public:
        SystemFunction system(std::chrono::microseconds time = std::chrono::microseconds(200)) {
            return [this, time](World&, float) {
                const int now = ++m_running;
                int most = m_most;
                while (now > most && !m_most.compare_exchange_weak(most, now)) {}
                test::keepBusy(time);
                m_running--;
            };
        }
        int most() const { return m_most; }

    private:
        std::atomic<int> m_running{0}, m_most{0};
    };
}

TEST_CASE("SystemAccess: a conflict is a write of what the other one uses (#496)") {
    int object = 0, another = 0;
    const SystemAccess readsA = SystemAccess().reads<A>();
    const SystemAccess writesA = SystemAccess().writes<A>();
    const SystemAccess readsAWritesB = SystemAccess().reads<A>().writes<B>();
    CHECK_FALSE(readsA.conflictsWith(readsA));
    CHECK(readsA.conflictsWith(writesA));
    CHECK(writesA.conflictsWith(readsA));
    CHECK(writesA.conflictsWith(writesA));
    CHECK_FALSE(readsA.conflictsWith(readsAWritesB));
    CHECK(writesA.conflictsWith(readsAWritesB));
    CHECK_FALSE(writesA.conflictsWith(SystemAccess().writes<B, C>()));
    CHECK_FALSE(SystemAccess().conflictsWith(writesA));

    const SystemAccess writesObject = SystemAccess().writesShared(&object);
    CHECK(writesObject.conflictsWith(SystemAccess().readsShared(&object)));
    CHECK_FALSE(writesObject.conflictsWith(SystemAccess().readsShared(&another)));

    // A runtime component is another one than the C++ type with the same number
    const std::size_t typeOfA = ecs_detail::typeId<A>();
    CHECK_FALSE(SystemAccess().writesRuntime(typeOfA).conflictsWith(writesA));
    CHECK(SystemAccess().writesRuntime(typeOfA).conflictsWith(SystemAccess().readsRuntime(typeOfA)));
}

TEST_CASE("World: systems without conflicts run at the same time (#496)" * mge::test::needsThreads()) {
    JobSystem jobs(2);
    World world;
    Overlap overlap;
    world.addSystem(SystemPhase::Update, "a", SystemAccess().writes<A>(), overlap.system());
    world.addSystem(SystemPhase::Update, "b", SystemAccess().writes<B>(), overlap.system());
    world.addSystem(SystemPhase::Update, "c", SystemAccess().writes<C>(), overlap.system());
    CHECK(world.hasParallelSystems(SystemPhase::Update));
    CHECK_FALSE(world.hasParallelSystems(SystemPhase::Fixed));
    CHECK(test::waitUntil([&] { // The machine may be running other programs
        world.run(SystemPhase::Update, kDt, &jobs);
        return overlap.most() == 3;
    }));
}

TEST_CASE("World: systems with conflicts, or that declare nothing, never run together (#496)") {
    JobSystem jobs(3);
    World world;
    Overlap conflict, undeclared;
    const std::chrono::microseconds time(50);
    world.addSystem(SystemPhase::Update, "writes", SystemAccess().writes<A>(), conflict.system(time));
    world.addSystem(SystemPhase::Update, "reads", SystemAccess().reads<A>(), conflict.system(time));
    CHECK_FALSE(world.hasParallelSystems(SystemPhase::Update));
    world.addSystem(SystemPhase::Update, "other", SystemAccess().writes<B>(), undeclared.system(time));
    CHECK(world.hasParallelSystems(SystemPhase::Update));
    const std::thread::id here = std::this_thread::get_id();
    bool onThisThread = true;
    world.addSystem(SystemPhase::Update, "anything", [&, run = undeclared.system(time)](World& w, float dt) {
        onThisThread = onThisThread && std::this_thread::get_id() == here;
        run(w, dt);
    });
    world.addSystem(SystemPhase::Update, "after", SystemAccess().writes<C>(), undeclared.system(time));
    for (int i = 0; i < 200; ++i) world.run(SystemPhase::Update, kDt, &jobs);
    CHECK(conflict.most() == 1);
    CHECK(undeclared.most() == 1);
    CHECK(onThisThread);
}

TEST_CASE("World: the same result in order and with several threads (#496)") {
    constexpr std::size_t kTypes = 6;
    constexpr int kEntities = 50;
    JobSystem jobs(3);
    Pcg32 rng(1496);
    for (int round = 0; round < 20; ++round) {
        World serial, parallel;
        std::array<ComponentTypeId, kTypes> types{};
        for (World* const world : {&serial, &parallel}) {
            for (std::size_t t = 0; t < kTypes; ++t) {
                types[t] = world->registry().registerRuntimeComponent("T" + std::to_string(t), 4, 4);
            }
            for (int i = 0; i < kEntities; ++i) {
                const Entity entity = world->registry().create();
                for (const ComponentTypeId type : types) world->registry().addRaw(entity, type);
            }
        }
        // Each one mixes what it reads into what it writes, so any other order gives other numbers
        for (std::uint32_t s = 0; s < 12; ++s) {
            const ComponentTypeId from = types[static_cast<std::size_t>(rng.range(0, int(kTypes)))];
            const ComponentTypeId to = types[static_cast<std::size_t>(rng.range(0, int(kTypes)))];
            const bool declared = rng.range(0, 5) > 0;
            const auto mix = [from, to, s](World& world, float) {
                const std::array<ComponentTypeId, 2> both{from, to};
                world.registry().eachRaw(both, [s](Entity entity, void** data) {
                    auto& out = *static_cast<std::uint32_t*>(data[1]);
                    out = out * 31u + *static_cast<std::uint32_t*>(data[0]) * 17u + s + entity.index;
                });
            };
            for (World* const world : {&serial, &parallel}) {
                if (declared) {
                    world->addSystem(SystemPhase::Fixed, "mix",
                                     SystemAccess().readsRuntime(from).writesRuntime(to), mix);
                } else {
                    world->addSystem(SystemPhase::Fixed, "mix", mix);
                }
            }
        }
        for (int step = 0; step < 50; ++step) {
            serial.run(SystemPhase::Fixed, kDt);
            parallel.run(SystemPhase::Fixed, kDt, &jobs);
        }
        const std::vector<Entity> entities = serial.registry().aliveEntities();
        bool same = true;
        for (const Entity entity : entities) {
            for (const ComponentTypeId type : types) {
                same = same && *static_cast<std::uint32_t*>(serial.registry().getRaw(entity, type)) ==
                                   *static_cast<std::uint32_t*>(parallel.registry().getRaw(entity, type));
            }
        }
        REQUIRE(same);
    }
}

TEST_CASE("World: deterministic keeps the order and the thread, also with a JobSystem (#496)") {
    JobSystem jobs(3);
    World world;
    const std::thread::id here = std::this_thread::get_id();
    std::vector<int> order; // Not declared, on purpose
    bool onThisThread = true;
    const auto note = [&](int what) {
        return [&, what](World&, float) {
            order.push_back(what);
            onThisThread = onThisThread && std::this_thread::get_id() == here;
            test::keepBusy(std::chrono::microseconds(100));
        };
    };
    world.addSystem(SystemPhase::Fixed, "0", SystemAccess().writes<A>(), note(0));
    world.addSystem(SystemPhase::Fixed, "1", SystemAccess().writes<B>(), note(1));
    world.addSystem(SystemPhase::Fixed, "2", SystemAccess().writes<C>(), note(2));
    world.setDeterministic(true);
    CHECK(world.deterministic());
    for (int i = 0; i < 20; ++i) world.run(SystemPhase::Fixed, kDt, &jobs);
    CHECK(onThisThread);
    REQUIRE(order.size() == 60);
    bool inOrder = true;
    for (int i = 0; i < 60; ++i) inOrder = inOrder && order[static_cast<std::size_t>(i)] == i % 3;
    CHECK(inOrder);
}

TEST_CASE("World: systems that run together can be the first to use a component, and add it (#496)") {
    JobSystem jobs(3);
    for (int round = 0; round < 100; ++round) {
        World world;
        std::vector<Entity> entities;
        for (int i = 0; i < 20; ++i) entities.push_back(world.registry().create());
        const auto addAll = [&entities](auto component) {
            return [&entities, component](World& w, float) {
                using T = decltype(component);
                for (const Entity entity : entities) w.registry().add<T>(entity, component);
                w.registry().remove<T>(entities.front());
            };
        };
        world.addSystem(SystemPhase::Update, "a", SystemAccess().writes<A>(), addAll(A{1}));
        world.addSystem(SystemPhase::Update, "b", SystemAccess().writes<B>(), addAll(B{2}));
        world.addSystem(SystemPhase::Update, "c", SystemAccess().writes<C>(), addAll(C{3}));
        world.run(SystemPhase::Update, kDt, &jobs);
        REQUIRE(world.registry().count<A>() == 19);
        REQUIRE(world.registry().get<B>(entities.back()).value == 2);
        REQUIRE(world.registry().get<C>(entities.back()).value == 3);
    }
}

TEST_CASE("World: systems added later, and a World that moves (#496)") {
    JobSystem jobs(2);
    World world;
    const Entity entity = world.registry().create();
    world.registry().add<A>(entity);
    world.registry().add<B>(entity);
    world.addSystem(SystemPhase::Update, "a", SystemAccess().writes<A>(),
                    [](World& w, float) { w.registry().each<A>([](Entity, A& a) { a.value++; }); });
    world.run(SystemPhase::Update, kDt, &jobs);
    world.addSystem(SystemPhase::Update, "b", SystemAccess().writes<B>(),
                    [](World& w, float) { w.registry().each<B>([](Entity, B& b) { b.value++; }); });
    world.run(SystemPhase::Update, kDt, &jobs);
    World moved = std::move(world);
    moved.run(SystemPhase::Update, kDt, &jobs);
    CHECK(moved.registry().get<A>(entity).value == 3);
    CHECK(moved.registry().get<B>(entity).value == 2);
}

TEST_CASE("World: the profiler times each system that runs together (#496)") {
    JobSystem jobs(2);
    Profiler profiler;
    World world;
    world.setProfiler(&profiler);
    std::atomic<int> withProfiler{0};
    const auto busy = [&](int microseconds) {
        return [&, microseconds](World& w, float) {
            if (w.profiler()) withProfiler++; // It is only for the main thread
            test::keepBusy(std::chrono::microseconds(microseconds));
        };
    };
    world.addSystem(SystemPhase::Update, "first", SystemAccess().writes<A>(), busy(3000));
    world.addSystem(SystemPhase::Update, "second", SystemAccess().writes<B>(), busy(1000));
    world.addSystem(SystemPhase::Update, "undeclared", busy(500));
    for (int frame = 0; frame < 2; ++frame) {
        profiler.beginFrame();
        world.run(SystemPhase::Update, kDt, &jobs);
        profiler.endFrame();
    }
    CHECK(withProfiler == 2); // The undeclared one
    const auto& entries = profiler.entries();
    REQUIRE(entries.size() == 3);
    const std::array<const char*, 3> names{"first", "second", "undeclared"};
    const std::array<float, 3> atLeast{2.9f, 0.9f, 0.4f};
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(entries[i].name == names[i]);
        CHECK(entries[i].calls == 1);
        CHECK(entries[i].lastMs > atLeast[i]);
        CHECK(entries[i].depth == entries[0].depth);
    }
}

TEST_CASE("World: systems that run together allocate nothing by themselves (#496)") {
    if (!countsAllocations()) return;
    JobSystem jobs(3);
    Profiler profiler;
    World world;
    world.setProfiler(&profiler);
    for (int i = 0; i < 50; ++i) world.registry().add<A>(world.registry().create());
    const auto touch = [](World& w, float) { w.registry().each<A>([](Entity, A&) {}); };
    world.addSystem(SystemPhase::Update, "one", SystemAccess().reads<A>().writes<B>(), touch);
    world.addSystem(SystemPhase::Update, "two", SystemAccess().reads<A>().writes<C>(), touch);
    std::uint64_t before = 0;
    // Any thread may run them for the first time quite late, and then its temporary lists grow once
    for (int i = 0; i < 1000; ++i) {
        if (i == 100) before = totalAllocations().count;
        profiler.beginFrame();
        world.run(SystemPhase::Update, kDt, &jobs);
        profiler.endFrame();
    }
    CHECK(totalAllocations().count - before < 20);
}

TEST_CASE("World: an exception of a system comes out of run, and it can go on (#496)") {
    JobSystem jobs(2);
    World world;
    Profiler profiler;
    world.setProfiler(&profiler);
    bool fails = true;
    std::atomic<int> others{0};
    world.addSystem(SystemPhase::Update, "fails", SystemAccess().writes<A>(), [&](World&, float) {
        if (fails) throw std::runtime_error("failure");
    });
    world.addSystem(SystemPhase::Update, "other", SystemAccess().writes<B>(),
                    [&](World&, float) { others++; });
    profiler.beginFrame();
    CHECK_THROWS_WITH_AS(world.run(SystemPhase::Update, kDt, &jobs), "failure", std::runtime_error);
    CHECK(world.profiler() == &profiler);
    CHECK_NOTHROW(world.registry().create()); // This thread isn't running a system any more
    fails = false;
    world.run(SystemPhase::Update, kDt, &jobs);
    profiler.endFrame();
    CHECK(others == 2);
}

#ifndef NDEBUG
namespace {
    std::atomic<int> failedAsserts{0};
}

TEST_CASE("Registry: Debug builds notice what a system uses without declaring it (#496)") {
    Log::setAssertHandler([](const char*, const char*, int, const std::string&) { failedAsserts++; });
    Registry other;
    Entity entity;
    ComponentTypeId raw = 0;
    // How many asserts fail when a system with this access does this
    const auto failures = [&](const SystemAccess& access, const SystemFunction& system) {
        World world;
        entity = world.registry().create();
        world.registry().add<A>(entity);
        world.registry().add<B>(entity);
        raw = world.registry().registerRuntimeComponent("Raw", 4, 4);
        world.registry().addRaw(entity, raw);
        world.addSystem(SystemPhase::Update, "system", access, system);
        failedAsserts = 0;
        world.run(SystemPhase::Update, kDt);
        return failedAsserts.load();
    };
    const SystemAccess readsA = SystemAccess().reads<A>();
    const SystemAccess writesA = SystemAccess().writes<A>();
    CHECK(failures(readsA, [&](World& w, float) { w.registry().get<A>(entity); }) == 0);
    CHECK(failures(readsA, [&](World& w, float) { w.registry().each<A>([](Entity, A&) {}); }) == 0);
    CHECK(failures(readsA, [&](World& w, float) { w.registry().tryGet<B>(entity); }) > 0);
    CHECK(failures(readsA, [&](World& w, float) { w.registry().each<A, B>([](Entity, A&, B&) {}); }) > 0);
    CHECK(failures(readsA, [&](World& w, float) { w.registry().remove<A>(entity); }) > 0);
    CHECK(failures(readsA, [&](World& w, float) { w.registry().add<A>(entity); }) > 0);
    CHECK(failures(writesA, [&](World& w, float) { w.registry().add<A>(entity); }) == 0);
    CHECK(failures(writesA, [&](World& w, float) { w.registry().remove<A>(entity); }) == 0);
    CHECK(failures(writesA, [&](World& w, float) { w.registry().create(); }) > 0);
    CHECK(failures(writesA, [&](World& w, float) { w.registry().destroy(entity); }) > 0);
    CHECK(failures(writesA, [&](World& w, float) { w.registry().getRaw(entity, raw); }) > 0);
    const SystemAccess readsRaw = SystemAccess().readsRuntime(raw);
    CHECK(failures(readsRaw, [&](World& w, float) { w.registry().getRaw(entity, raw); }) == 0);
    CHECK(failures(readsRaw, [&](World& w, float) { w.registry().removeRaw(entity, raw); }) > 0);
    CHECK(failures(readsRaw, [&](World& w, float) { w.registry().addRaw(entity, raw); }) > 0);
    // Another registry is its own business
    CHECK(failures(readsA, [&](World&, float) { other.add<B>(other.create()); }) == 0);
    Log::setAssertHandler(nullptr);
}
#endif

TEST_CASE("Application: runs the systems of its phases together (#496)" * mge::test::needsThreads()) {
    struct App : Application {
        explicit App(const ApplicationConfig& config) : Application(config) {}
        Overlap overlap;
        bool onInit() override {
            for (const SystemPhase phase : {SystemPhase::Update, SystemPhase::Render}) {
                world().addSystem(phase, "a", SystemAccess().writes<A>(), overlap.system());
                world().addSystem(phase, "b", SystemAccess().writes<B>(), overlap.system());
            }
            return true;
        }
        void onUpdate(float) override {
            if (overlap.most() == 2) requestStop();
        }
    };
    ApplicationConfig config;
    config.headless = true;
    config.maxFrames = 2000; // The machine may be running other programs
    App app(config);
    CHECK(app.run() == 0);
    CHECK(app.overlap.most() == 2);

    config.maxFrames = 20;
    App inOrder(config);
    inOrder.world().setDeterministic(true);
    CHECK(inOrder.run() == 0);
    CHECK(inOrder.overlap.most() == 1);
}
