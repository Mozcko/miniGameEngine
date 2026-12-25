#include <doctest/doctest.h>

#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Profiler.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace mge;

TEST_CASE("Profiler: nested scopes have depth 0/1 and parent time >= child time") {
    Profiler profiler;
    profiler.beginFrame();
    {
        MGE_PROFILE_SCOPE(profiler, "parent");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        {
            MGE_PROFILE_SCOPE(profiler, "child");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    profiler.endFrame();

    const auto& entries = profiler.entries();
    REQUIRE(entries.size() == 2);
    CHECK(entries[0].name == "parent");
    CHECK(entries[0].depth == 0);
    CHECK(entries[1].name == "child");
    CHECK(entries[1].depth == 1);
    CHECK(entries[0].lastMs >= entries[1].lastMs);
}

TEST_CASE("Profiler: call counter (calls) per frame") {
    Profiler profiler;
    profiler.beginFrame();
    for (int i = 0; i < 5; ++i) {
        MGE_PROFILE_SCOPE(profiler, "work");
    }
    profiler.endFrame();

    const auto& entries = profiler.entries();
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].name == "work");
    CHECK(entries[0].calls == 5);

    // Next frame with 2 calls
    profiler.beginFrame();
    for (int i = 0; i < 2; ++i) {
        MGE_PROFILE_SCOPE(profiler, "work");
    }
    profiler.endFrame();

    CHECK(entries[0].calls == 2);
}

TEST_CASE("Profiler: stable entry ordering across frames") {
    Profiler profiler;
    profiler.beginFrame();
    { MGE_PROFILE_SCOPE(profiler, "first"); }
    { MGE_PROFILE_SCOPE(profiler, "second"); }
    { MGE_PROFILE_SCOPE(profiler, "third"); }
    profiler.endFrame();

    REQUIRE(profiler.entries().size() == 3);
    CHECK(profiler.entries()[0].name == "first");
    CHECK(profiler.entries()[1].name == "second");
    CHECK(profiler.entries()[2].name == "third");

    // Frame 2: executed in a different order
    profiler.beginFrame();
    { MGE_PROFILE_SCOPE(profiler, "third"); }
    { MGE_PROFILE_SCOPE(profiler, "first"); }
    profiler.endFrame();

    REQUIRE(profiler.entries().size() == 3);
    CHECK(profiler.entries()[0].name == "first");
    CHECK(profiler.entries()[1].name == "second");
    CHECK(profiler.entries()[2].name == "third");
}

TEST_CASE("Profiler: disabled profiler records no entries or measurements") {
    Profiler profiler;
    profiler.setEnabled(false);
    CHECK_FALSE(profiler.enabled());

    profiler.beginFrame();
    { MGE_PROFILE_SCOPE(profiler, "work"); }
    profiler.endFrame();

    CHECK(profiler.entries().empty());
}

TEST_CASE("Profiler: averageMs converges toward lastMs") {
    Profiler profiler;
    std::vector<float> lastMsValues;
    lastMsValues.reserve(30);
    for (int frame = 0; frame < 30; ++frame) {
        profiler.beginFrame();
        profiler.begin("task");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        profiler.end();
        profiler.endFrame();

        const auto& entries = profiler.entries();
        REQUIRE(entries.size() == 1);
        lastMsValues.push_back(entries[0].lastMs);
    }
    const auto& e = profiler.entries();
    REQUIRE(e.size() == 1);
    CHECK(e[0].averageMs > 0.0f);
    const auto [minIt, maxIt] = std::minmax_element(lastMsValues.begin(), lastMsValues.end());
    CHECK(e[0].averageMs >= *minIt);
    CHECK(e[0].averageMs <= *maxIt);
}

TEST_CASE("Profiler: Application with World and two systems produces entries with the system names") {
    struct TestProfilerApp : public Application {
        explicit TestProfilerApp(ApplicationConfig cfg) : Application(std::move(cfg)) {}
    };

    ApplicationConfig config;
    config.headless = true;
    config.maxFrames = 3;
    TestProfilerApp app(config);
    app.setClock(std::make_unique<ManualClock>(1.0 / 60.0));

    bool sysARan = false;
    bool sysBRan = false;

    app.world().addSystem(SystemPhase::Update, "SystemAlpha", [&](World&, float) { sysARan = true; });
    app.world().addSystem(SystemPhase::Update, "SystemBeta", [&](World&, float) { sysBRan = true; });

    const int exitCode = app.run();
    CHECK(exitCode == 0);
    CHECK(sysARan);
    CHECK(sysBRan);

    const auto& entries = app.profiler().entries();
    bool foundAlpha = false;
    bool foundBeta = false;
    bool foundFrame = false;
    bool foundUpdate = false;

    for (const auto& entry : entries) {
        if (entry.name == "SystemAlpha") {
            foundAlpha = true;
            CHECK(entry.calls == 1);
        }
        if (entry.name == "SystemBeta") {
            foundBeta = true;
            CHECK(entry.calls == 1);
        }
        if (entry.name == "frame") {
            foundFrame = true;
        }
        if (entry.name == "update") {
            foundUpdate = true;
        }
    }
    CHECK(foundAlpha);
    CHECK(foundBeta);
    CHECK(foundFrame);
    CHECK(foundUpdate);
}

namespace {
    const Profiler::Entry* findScope(const Profiler& profiler, const std::string& name) {
        for (const Profiler::Entry& entry : profiler.entries())
            if (entry.name == name) return &entry;
        return nullptr;
    }

    void sharedSite(Profiler& profiler) {
        MGE_PROFILE_SCOPE(profiler, "shared");
    }
}

TEST_CASE("Profiler: one scope site serves several profilers, also one after another (#500)") {
    Profiler a;
    auto b = std::make_unique<Profiler>();
    a.beginFrame();
    b->beginFrame();
    { MGE_PROFILE_SCOPE(*b, "first in b"); } // The shared name is not the first entry in b
    for (int i = 0; i < 3; i++) {
        sharedSite(a);
        sharedSite(*b);
    }
    a.endFrame();
    b->endFrame();
    REQUIRE(findScope(a, "shared"));
    CHECK(findScope(a, "shared")->calls == 3);
    REQUIRE(findScope(*b, "shared"));
    CHECK(findScope(*b, "shared")->calls == 3);
    CHECK(findScope(*b, "first in b")->calls == 1);

    b.reset();
    b = std::make_unique<Profiler>(); // Maybe at the same address, but with no entries yet
    b->beginFrame();
    sharedSite(*b);
    b->endFrame();
    REQUIRE(b->entries().size() == 1);
    CHECK(b->entries()[0].name == "shared");
    CHECK(b->entries()[0].calls == 1);
}

#if !defined(TRACY_ENABLE) // Tracy only takes literals here
TEST_CASE("Profiler: names built at run time aren't mixed up, whatever scope they come from (#500)") {
    Profiler profiler;
    profiler.beginFrame();
    char buffer[16];
    for (int i = 0; i < 4; i++) {
        std::snprintf(buffer, sizeof buffer, "level %d", i % 2);
        const char* text = i == 0 ? "start" : "later";
        MGE_PROFILE_SCOPE(profiler, buffer);
        MGE_PROFILE_SCOPE(profiler, text);
        MGE_PROFILE_SCOPE(profiler, "enemy " + std::to_string(i));
    }
    profiler.endFrame();
    CHECK(findScope(profiler, "level 0")->calls == 2);
    CHECK(findScope(profiler, "level 1")->calls == 2);
    CHECK(findScope(profiler, "start")->calls == 1);
    CHECK(findScope(profiler, "later")->calls == 3);
    for (int i = 0; i < 4; i++) CHECK(findScope(profiler, "enemy " + std::to_string(i))->calls == 1);
}
#endif

TEST_CASE("Profiler: a copied ProfileSite looks its name up again (#500)") {
    struct Named {
        std::string name;
        ProfileSite site;
    };
    const auto run = [](Profiler& profiler, Named& named) {
        MGE_PROFILE_SCOPE_AT(profiler, named.name, named.site);
    };
    Profiler profiler;
    profiler.beginFrame();
    Named a{"a", {}};
    run(profiler, a);
    Named b = a;
    b.name = "b";
    run(profiler, b);
    a = b;
    run(profiler, a);
    run(profiler, a);
    profiler.endFrame();
    CHECK(findScope(profiler, "a")->calls == 1);
    CHECK(findScope(profiler, "b")->calls == 3);
}

TEST_CASE("Profiler: times agree with steady_clock (#500)") {
    Profiler profiler;
    profiler.beginFrame();
    const auto start = std::chrono::steady_clock::now();
    {
        MGE_PROFILE_SCOPE(profiler, "sleep");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const float outside =
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    profiler.endFrame();
    const float measured = findScope(profiler, "sleep")->lastMs;
    CHECK(measured > 19.9f);
    CHECK(measured < outside + 0.1f);
}
