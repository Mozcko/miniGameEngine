// Groups of components (#502): the same entities and values as without one, packed in the same order
#include <doctest/doctest.h>

#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace mge;

namespace {
    struct A {
        std::uint32_t value = 0;
    };
    struct B {
        std::string value; // Not trivial: it is moved when places change
    };
    struct C {
        std::unique_ptr<int> value; // Can't be copied
    };
    struct Other {};

    using Visit = std::pair<std::uint32_t, std::uint32_t>; // Entity index, value

    std::vector<Visit> visits(Registry& registry) {
        std::vector<Visit> result;
        registry.each<A, B>([&](Entity e, A& a, B& b) {
            CHECK(b.value == "b" + std::to_string(a.value));
            CHECK(&a == registry.tryGet<A>(e));
            CHECK(&b == registry.tryGet<B>(e));
            result.emplace_back(e.index, a.value);
        });
        std::sort(result.begin(), result.end());
        return result;
    }

    // That those of the group are together, in the same order in both
    void checkPacked(Registry& registry) {
        const A* previousA = nullptr;
        const B* previousB = nullptr;
        std::size_t count = 0;
        registry.each<A, B>([&](Entity, A& a, B& b) {
            if (previousA) {
                CHECK(&a == previousA + 1);
                CHECK(&b == previousB + 1);
            }
            previousA = &a;
            previousB = &b;
            count++;
        });
        CHECK(count == registry.groupSize<A, B>());
    }
}

TEST_CASE("ECS group: the entities with all components are together, whenever they get them (#502)") {
    Registry registry;
    std::vector<Entity> entities;
    for (std::uint32_t i = 0; i < 40; ++i) {
        entities.push_back(registry.create());
        if (i % 2 == 0) registry.add<A>(entities[i], i);
        if (i % 3 == 0) registry.add<B>(entities[i], "b" + std::to_string(i));
    }
    CHECK(registry.groupSize<A, B>() == 0);
    const std::vector<Visit> before = visits(registry);
    CHECK(before.size() == 7);

    REQUIRE(registry.group<A, B>()); // With what is there already
    CHECK(registry.groupSize<A, B>() == 7);
    CHECK(visits(registry) == before);
    checkPacked(registry);

    // In either order, and replacing one
    registry.add<B>(entities[2], "b2");
    registry.add<A>(entities[3], 3u);
    A& replaced = registry.add<A>(entities[0], 100u);
    CHECK(replaced.value == 100);
    registry.get<B>(entities[0]).value = "b100";
    CHECK(registry.groupSize<A, B>() == 9);
    CHECK(registry.get<A>(entities[3]).value == 3);
    checkPacked(registry);

    // Removing one of them, both, or the entity
    registry.remove<A>(entities[6]);
    registry.remove<B>(entities[12]);
    registry.remove<B>(entities[12]); // It has none any more
    registry.destroy(entities[18]);
    CHECK(registry.groupSize<A, B>() == 6);
    CHECK_FALSE(registry.has<A>(entities[6]));
    CHECK(registry.get<B>(entities[6]).value == "b6");
    CHECK(registry.get<A>(entities[12]).value == 12);
    checkPacked(registry);
    CHECK(visits(registry) == std::vector<Visit>{{0, 100}, {2, 2}, {3, 3}, {24, 24}, {30, 30}, {36, 36}});

    // The order of the types doesn't matter, and the other queries still work
    std::size_t count = 0;
    registry.each<B, A>([&](Entity, B& b, A& a) { count += b.value == "b" + std::to_string(a.value); });
    CHECK(count == 6);
    CHECK(registry.view<A, B>().count() == 6);
    count = 0;
    registry.each<A>([&](Entity, A&) { count++; });
    CHECK(count == registry.count<A>());
    registry.add<Other>(entities[2]);
    registry.add<Other>(entities[4]);
    std::vector<std::uint32_t> three;
    registry.each<A, B, Other>([&](Entity e, A&, B&, Other&) { three.push_back(e.index); });
    CHECK(three == std::vector<std::uint32_t>{2});
}

TEST_CASE("ECS group: a query over some of its components also visits those outside (#502)") {
    Registry registry;
    REQUIRE(registry.group<A, B, Other>());
    for (std::uint32_t i = 0; i < 10; ++i) {
        const Entity e = registry.create();
        registry.add<A>(e, i);
        registry.add<B>(e, "b" + std::to_string(i));
        if (i < 4) registry.add<Other>(e);
    }
    CHECK(visits(registry).size() == 10);
    CHECK(registry.view<A, B, Other>().count() == 4);
    CHECK(registry.groupSize<A, B, Other>() == 4);
    CHECK(registry.groupSize<A, B>() == 0);
}

TEST_CASE("ECS group: a component is in one group only (#502)") {
    Registry registry;
    CHECK(registry.group<A, B>()); // Before anything has them
    CHECK(registry.group<A, B>());
    CHECK(registry.group<B, A>()); // It is the same
    CHECK_FALSE(registry.group<A, C>());
    CHECK_FALSE(registry.group<A, B, C>());
    CHECK(registry.group<C, Other>()); // The attempts have left nothing
    CHECK_FALSE(registry.group<A, C>());

    // Components that can't be copied, and empty ones
    Entity last;
    for (int i = 0; i < 5; ++i) {
        last = registry.create();
        registry.add<C>(last, std::make_unique<int>(i));
        if (i % 2 == 0) registry.add<Other>(last);
    }
    int sum = 0;
    registry.each<C, Other>([&](Entity, C& c, Other&) { sum += *c.value; });
    CHECK(sum == 0 + 2 + 4);
}

TEST_CASE("ECS group: the same as without one after thousands of random changes (#502)") {
    Registry grouped, plain;
    grouped.group<A, B>();
    Pcg32 rng(502);
    std::vector<Entity> entities;
    for (int step = 0; step < 6000; ++step) {
        const std::uint32_t action = static_cast<std::uint32_t>(rng.range(0, 9));
        if (action < 2 || entities.empty()) {
            const Entity e = grouped.create();
            REQUIRE(plain.create() == e);
            entities.push_back(e);
            continue;
        }
        const std::size_t which = static_cast<std::size_t>(rng.range(0, static_cast<int>(entities.size())));
        const Entity e = entities[which];
        for (Registry* registry : {&grouped, &plain}) {
            // "b" is always the text for the value of A, or what it will be
            if (action < 4)
                CHECK(registry->add<A>(e, e.index * 7u).value == e.index * 7u);
            else if (action < 6)
                CHECK(registry->add<B>(e, "b" + std::to_string(e.index * 7u)).value.size() > 1);
            else if (action == 6)
                registry->remove<A>(e);
            else if (action == 7)
                registry->remove<B>(e);
            else
                registry->destroy(e);
        }
        if (action == 8) {
            entities[which] = entities.back();
            entities.pop_back();
        }
        if (step % 50 == 0) {
            CHECK(visits(grouped) == visits(plain));
            CHECK(grouped.count<A>() == plain.count<A>());
            checkPacked(grouped);
        }
    }
    CHECK(grouped.groupSize<A, B>() > 20);
}

TEST_CASE("ECS group: components and entities may come and go during each, as without one (#502)") {
    // What a callback sees with and without the group: the entities there were at the start, except those
    // that have lost a component by the time it is their turn
    const auto run = [](bool asGroup, auto&& change) {
        Registry registry;
        if (asGroup) registry.group<A, B>();
        std::vector<Entity> entities;
        for (std::uint32_t i = 0; i < 100; ++i) {
            entities.push_back(registry.create());
            registry.add<A>(entities.back(), i);
            registry.add<B>(entities.back(), "b" + std::to_string(i));
        }
        std::vector<std::uint32_t> seen;
        registry.each<A, B>([&](Entity e, A& a, B& b) {
            CHECK(b.value == "b" + std::to_string(a.value));
            CHECK(a.value == e.index);
            seen.push_back(a.value);
            change(registry, entities, e);
        });
        std::sort(seen.begin(), seen.end());
        CHECK(std::adjacent_find(seen.begin(), seen.end()) == seen.end()); // Each once
        return seen;
    };
    using Entities = std::vector<Entity>;

    SUBCASE("New ones aren't visited") {
        const auto spawn = [](Registry& registry, const Entities&, Entity e) {
            if (e.index % 10 != 0) return;
            for (int i = 0; i < 50; ++i) {
                const Entity created = registry.create();
                registry.add<A>(created, created.index);
                registry.add<B>(created, "b" + std::to_string(created.index));
            }
        };
        CHECK(run(true, spawn).size() == 100);
        CHECK(run(false, spawn).size() == 100);
    }
    SUBCASE("The current one loses a component or is destroyed") {
        const auto removeA = [](Registry& registry, const Entities&, Entity e) { registry.remove<A>(e); };
        CHECK(run(true, removeA).size() == 100);
        const auto destroy = [](Registry& registry, const Entities&, Entity e) { registry.destroy(e); };
        CHECK(run(true, destroy).size() == 100);
    }
    SUBCASE("Others are destroyed or lose one before their turn") {
        const auto after = [](Registry& registry, const Entities& entities, Entity e) {
            if (e.index != 0) return;
            for (std::size_t i = 50; i < 70; ++i) registry.destroy(entities[i]);
            for (std::size_t i = 70; i < 90; ++i) registry.remove<B>(entities[i]);
        };
        const std::vector<std::uint32_t> seen = run(true, after);
        CHECK(seen.size() == 60);
        CHECK(seen == run(false, after));
    }
    SUBCASE("An each inside another, and one after the other") {
        const auto nested = [](Registry& registry, const Entities&, Entity e) {
            if (e.index != 5) return;
            std::size_t inner = 0;
            registry.each<A, B>([&](Entity other, A&, B&) {
                inner++;
                if (other.index >= 90) registry.destroy(other);
            });
            CHECK(inner == 100);
            registry.each<A, B>([&](Entity, A&, B&) { inner++; });
            CHECK(inner == 190);
        };
        CHECK(run(true, nested).size() == 90);
        CHECK(run(true, nested) == run(false, nested));
    }
    SUBCASE("Another group's changes don't matter") {
        const auto other = [](Registry& registry, const Entities&, Entity e) {
            if (e.index == 0) registry.group<C, Other>();
            registry.add<Other>(e);
            registry.add<C>(e);
        };
        CHECK(run(true, other).size() == 100);
    }
}

TEST_CASE("ECS group: each can throw (#502)") {
    Registry registry;
    registry.group<A, B>();
    for (std::uint32_t i = 0; i < 3; ++i) {
        const Entity e = registry.create();
        registry.add<A>(e, i);
        registry.add<B>(e);
    }
    const auto failing = [&] { registry.each<A, B>([](Entity, A&, B&) { throw 1; }); };
    CHECK_THROWS_AS(failing(), int);
    registry.add<A>(registry.create()); // It doesn't look for the iteration that ended
    std::size_t count = 0;
    registry.each<A, B>([&](Entity, A&, B&) { count++; });
    CHECK(count == 3);
}

TEST_CASE("ECS group of runtime components (#502)") {
    Registry registry;
    const std::array<ComponentTypeId, 4> types = {
        registry.registerRuntimeComponent("first", 4, 4), registry.registerRuntimeComponent("second", 24, 8),
        registry.registerRuntimeComponent("tag", 0, 1), registry.registerRuntimeComponent("fourth", 4, 4)};
    const auto valueOf = [&](Entity e, std::size_t type) -> std::uint32_t& {
        return *static_cast<std::uint32_t*>(registry.getRaw(e, types[type]));
    };
    std::vector<Entity> entities;
    for (std::uint32_t i = 0; i < 300; ++i) {
        const Entity e = registry.create();
        entities.push_back(e);
        if (i == 150) REQUIRE(registry.groupRaw(types.data(), 3));
        for (std::size_t type = 0; type < 3; ++type) {
            if (type == 2 && i % 3 == 0) continue;
            void* data = registry.addRaw(e, types[type]);
            REQUIRE(data == registry.getRaw(e, types[type])); // Where it has ended up
            if (type < 2) *static_cast<std::uint32_t*>(data) = i * 10 + static_cast<std::uint32_t>(type);
        }
    }
    const auto check = [&](std::size_t expected) {
        std::size_t count = 0;
        const std::uint32_t* previous = nullptr;
        std::size_t apart = 0;
        registry.eachRaw(types.data(), 3, [&](Entity e, void** data) {
            const auto* first = static_cast<const std::uint32_t*>(data[0]);
            CHECK(*first == e.index * 10);
            CHECK(*static_cast<const std::uint32_t*>(data[1]) == e.index * 10 + 1);
            CHECK(data[0] == registry.getRaw(e, types[0]));
            if (previous && first != previous + 1) apart++;
            previous = first;
            count++;
        });
        CHECK(count == expected);
        CHECK(apart <= count / ecs_detail::RawPool::kPageSize); // Only between pages
    };
    check(200);
    registry.removeRaw(entities[1], types[0]);
    registry.destroy(entities[2]);
    registry.addRaw(entities[3], types[2]);
    check(199);
    for (std::uint32_t i = 4; i < 300; ++i) {
        if (i % 3 == 0) continue;
        CHECK(valueOf(entities[i], 0) == i * 10);
        CHECK(valueOf(entities[i], 1) == i * 10 + 1);
    }

    // Changes during eachRaw: those still to visit that are left, once each, and not the new ones
    std::vector<Entity> seen;
    std::size_t destroyed = 0;
    registry.eachRaw(types.data(), 3, [&](Entity e, void** data) {
        CHECK(*static_cast<const std::uint32_t*>(data[0]) == e.index * 10);
        seen.push_back(e);
        if (seen.size() != 5) return;
        for (std::size_t k = 200; k < 300; ++k) {
            const bool visited = std::find(seen.begin(), seen.end(), entities[k]) != seen.end();
            if (visited || !registry.hasRaw(entities[k], types[2])) continue;
            registry.destroy(entities[k]);
            destroyed++;
        }
        for (int k = 0; k < 100; ++k) {
            const Entity created = registry.create();
            for (std::size_t type = 0; type < 3; ++type) registry.addRaw(created, types[type]);
        }
    });
    CHECK(destroyed > 50);
    CHECK(seen.size() == 199 - destroyed);
    std::sort(seen.begin(), seen.end(), [](Entity a, Entity b) { return a.index < b.index; });
    CHECK(std::adjacent_find(seen.begin(), seen.end()) == seen.end());

    // Mistakes
    const std::array<ComponentTypeId, 2> twice = {types[3], types[3]};
    const std::array<ComponentTypeId, 2> unknown = {types[3], 99};
    const std::array<ComponentTypeId, 2> taken = {types[3], types[0]};
    CHECK_FALSE(registry.groupRaw(twice.data(), 2));
    CHECK_FALSE(registry.groupRaw(unknown.data(), 2));
    CHECK_FALSE(registry.groupRaw(taken.data(), 2));
    CHECK_FALSE(registry.groupRaw(types.data(), 1));
    CHECK_FALSE(registry.groupRaw(nullptr, 2));
    const std::array<ComponentTypeId, 3> reordered = {types[2], types[0], types[1]};
    CHECK(registry.groupRaw(reordered.data(), 3)); // The same group
}

#ifndef NDEBUG
TEST_CASE("ECS group: a system that adds or removes one component has to write all (#502)") {
    static int failedAsserts = 0;
    Log::setAssertHandler([](const char*, const char*, int, const std::string&) { failedAsserts++; });
    const auto failures = [](const SystemAccess& access, auto&& change) {
        World world;
        world.registry().group<A, B>();
        const std::array<ComponentTypeId, 2> raw = {world.registry().registerRuntimeComponent("one", 4, 4),
                                                    world.registry().registerRuntimeComponent("two", 4, 4)};
        world.registry().groupRaw(raw.data(), 2);
        const Entity has = world.registry().create(), hasNot = world.registry().create();
        world.registry().add<A>(has);
        world.registry().addRaw(has, raw[0]);
        world.addSystem(SystemPhase::Update, "system", access,
                        [&](World& w, float) { change(w.registry(), has, hasNot); });
        failedAsserts = 0;
        world.run(SystemPhase::Update, 0.0f);
        return failedAsserts;
    };
    const SystemAccess one = SystemAccess().writes<A>().writesRuntime(0);
    const SystemAccess both = SystemAccess().writes<A, B>().writesRuntime(0).writesRuntime(1);
    CHECK(failures(one, [](Registry& r, Entity has, Entity) { r.add<A>(has, 1u); }) ==
          0); // It has it already
    CHECK(failures(one, [](Registry& r, Entity, Entity hasNot) { r.remove<A>(hasNot); }) == 0);
    CHECK(failures(one, [](Registry& r, Entity, Entity hasNot) { r.add<A>(hasNot); }) == 1);
    CHECK(failures(one, [](Registry& r, Entity has, Entity) { r.remove<A>(has); }) == 1);
    CHECK(failures(one, [](Registry& r, Entity, Entity hasNot) { r.addRaw(hasNot, 0); }) == 1);
    CHECK(failures(one, [](Registry& r, Entity has, Entity) { r.removeRaw(has, 0); }) == 1);
    CHECK(failures(one, [](Registry& r, Entity, Entity) { r.group<C, Other>(); }) > 0);
    CHECK(failures(both, [](Registry& r, Entity has, Entity hasNot) {
              r.add<A>(hasNot);
              r.remove<A>(has);
              r.addRaw(hasNot, 0);
              r.removeRaw(has, 0);
          }) == 0);
    Log::setAssertHandler(nullptr);
}
#endif
