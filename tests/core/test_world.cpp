// Large worlds (#224): floating origin, world partition, cell streaming
#include <doctest/doctest.h>
#include <mge/core/Jobs.h>
#include <mge/core/Particles.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>
#include <mge/core/world/FloatingOrigin.h>
#include <mge/core/world/WorldPartition.h>

#include <algorithm>
#include <cmath>

using namespace mge;

TEST_CASE("FloatingOrigin: rebases past the threshold, snapped, moving roots and calling listeners") {
    FloatingOrigin origin(100.0, 10.0);
    Registry registry;
    const Entity root = registry.create();
    registry.add<Transform>(root).position = {150.0f, 2.0f, 0.0f};
    const Entity child = registry.create();
    registry.add<Transform>(child).position = {1.0f, 0.0f, 0.0f};
    registry.add<Parent>(child).entity = root;
    glm::vec3 heard(0.0f);
    const int id = origin.addListener([&](const glm::vec3& s) { heard += s; });

    CHECK_FALSE(origin.update(registry, glm::vec3(99.0f, 0.0f, 0.0f)).has_value());
    const std::optional<glm::vec3> shift = origin.update(registry, glm::vec3(153.0f, 2.0f, -4.0f));
    REQUIRE(shift.has_value());
    CHECK(*shift == glm::vec3(150.0f, 0.0f, 0.0f)); // Snapped to the 10 m grid
    CHECK(origin.origin() == glm::dvec3(150.0, 0.0, 0.0));
    CHECK(heard == *shift);
    CHECK(registry.get<Transform>(root).position == glm::vec3(0.0f, 2.0f, 0.0f));
    CHECK(registry.get<Transform>(child).position == glm::vec3(1.0f, 0.0f, 0.0f)); // Relative to its parent
    CHECK(origin.toWorld({1.0f, 2.0f, 3.0f}) == glm::dvec3(151.0, 2.0, 3.0));
    CHECK(origin.toLocal({151.0, 2.0, 3.0}) == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(origin.rebaseCount() == 1);

    origin.removeListener(id);
    const glm::vec3 teleport = origin.recenter({1.0e6, 0.0, 0.0});
    CHECK(teleport.x == doctest::Approx(1.0e6 - 150.0));
    CHECK(heard == glm::vec3(150.0f, 0.0f, 0.0f)); // Removed listener not called
}

TEST_CASE("FloatingOrigin: world-space particles move with the rebase, local-space ones don't") {
    ParticleEmitterDesc desc;
    desc.rate = 0.0f;
    desc.worldSpace = true;
    ParticleEmitter world(desc);
    world.burst(3, glm::vec3(500.0f, 0.0f, 0.0f));
    desc.worldSpace = false;
    ParticleEmitter local(desc);
    local.burst(3, glm::vec3(500.0f, 0.0f, 0.0f));
    const glm::vec3 before = world.worldPosition(world.particles()[0]);
    const glm::vec3 localBefore = local.particles()[0].position;
    world.shiftOrigin({500.0f, 0.0f, 0.0f});
    local.shiftOrigin({500.0f, 0.0f, 0.0f});
    CHECK(world.worldPosition(world.particles()[0]).x == doctest::Approx(before.x - 500.0f));
    CHECK(local.particles()[0].position == localBefore);
}

namespace {
    // A body walking 1.5 m/s along x at 60 Hz from `start` (world); returns the largest error of a step
    // against the exact 1.5 / 60 m, measured on the world position each step
    double walkJitter(double start, bool floatingOrigin, std::vector<glm::dvec3>* trail = nullptr) {
        FloatingOrigin origin(32.0, 16.0); // Rebases a few times during the walk
        Registry registry;
        const Entity body = registry.create();
        if (floatingOrigin) {
            origin.recenter({start, 0.0, 0.0});
            registry.add<Transform>(body).position = glm::vec3(0.0f);
        } else {
            registry.add<Transform>(body).position = glm::vec3(float(start), 0.0f, 0.0f);
        }
        const float step = 1.5f / 60.0f;
        double worst = 0.0;
        glm::dvec3 previous = origin.toWorld(registry.get<Transform>(body).position);
        for (int i = 0; i < 60 * 60; ++i) { // One minute: 90 m
            registry.get<Transform>(body).position.x += step;
            if (floatingOrigin) origin.update(registry, registry.get<Transform>(body).position);
            const glm::dvec3 now = origin.toWorld(registry.get<Transform>(body).position);
            worst = std::max(worst, std::abs((now.x - previous.x) - double(step)));
            previous = now;
            if (trail) trail->push_back(now);
        }
        return worst;
    }
} // namespace

TEST_CASE("FloatingOrigin: motion stays smooth 100 km from the world origin (jitter < 1 mm)") {
    const double withoutOrigin = walkJitter(100000.0, false);
    const double withOrigin = walkJitter(100000.0, true);
    CHECK(withoutOrigin > 0.001); // Float positions at 100 km: steps rounded to ~8 mm
    CHECK(withOrigin < 0.001);
    CHECK(withOrigin < withoutOrigin / 100.0);
    // Deterministic: the same walk twice gives the same world positions
    std::vector<glm::dvec3> a, b;
    walkJitter(100000.0, true, &a);
    walkJitter(100000.0, true, &b);
    CHECK(a == b);
}

TEST_CASE("FloatingOrigin: a long walk rebases and keeps local positions small") {
    FloatingOrigin origin(256.0, 64.0);
    Registry registry;
    const Entity body = registry.create();
    registry.add<Transform>(body);
    float maxLocal = 0.0f;
    for (int i = 0; i < 20000; ++i) { // 20 km in 1 m steps
        registry.get<Transform>(body).position.z += 1.0f;
        origin.update(registry, registry.get<Transform>(body).position);
        maxLocal = std::max(maxLocal, glm::length(registry.get<Transform>(body).position));
    }
    CHECK(maxLocal <= 257.0f);
    CHECK(origin.rebaseCount() > 50);
    CHECK(origin.toWorld(registry.get<Transform>(body).position).z == doctest::Approx(20000.0));
}

TEST_CASE("WorldPartition: loads nearest first, caps loads per update, unloads with hysteresis") {
    PartitionSettings settings;
    settings.cellSize = 100.0;
    settings.loadRadius = 150.0;
    settings.unloadRadius = 250.0;
    settings.maxLoadsPerUpdate = 3;
    WorldPartition partition(settings);
    CHECK(partition.cellOf({-1.0, 50.0, 199.0}) == CellCoord{-1, 0, 1});

    WorldPartition::Changes first = partition.update({50.0, 0.0, 50.0});
    REQUIRE(first.load.size() == 3);
    CHECK(first.load[0] == CellCoord{0, 0, 0}); // The cell under the focus first
    std::size_t total = first.load.size();
    for (int i = 0; i < 20; ++i) total += partition.update({50.0, 0.0, 50.0}).load.size();
    // Cells whose nearest point is within 150 m of (50, 50): the 3×3 block around it + the 4 axis neighbours
    // at 2
    CHECK(total == 13);
    CHECK(partition.residentCount() == 13);

    // Step a little past the load radius of the far cells and back: nothing unloads (hysteresis)
    WorldPartition::Changes moved = partition.update({120.0, 0.0, 50.0});
    CHECK(moved.unload.empty());
    moved = partition.update({50.0, 0.0, 50.0});
    CHECK(moved.unload.empty());
    CHECK(partition.resident({0, 0, 0}));
    // Far away: everything unloads
    const std::size_t resident = partition.residentCount();
    const WorldPartition::Changes away = partition.update({5000.0, 0.0, 50.0});
    CHECK(away.unload.size() == resident);
}

TEST_CASE("partitionScene: roots go to the cell under them with cell-relative positions; children follow") {
    Reflection reflection;
    registerCoreComponents(reflection);
    Registry source;
    const Entity a = source.create();
    source.add<Transform>(a).position = {10.0f, 1.0f, 10.0f};
    const Entity b = source.create();
    source.add<Transform>(b).position = {250.0f, 0.0f, -30.0f};
    const Entity bChild = source.create();
    source.add<Transform>(bChild).position = {-200.0f, 0.0f, 0.0f}; // Relative: stays with b's cell
    source.add<Parent>(bChild).entity = b;
    const json::Value scene = saveScene(source, reflection);

    PartitionSettings settings;
    settings.cellSize = 100.0;
    WorldPartition partition(settings);
    const std::map<CellCoord, json::Value> cells = partitionScene(scene, partition, {1000.0, 0.0, 0.0});
    REQUIRE(cells.size() == 2);
    REQUIRE(cells.count({10, 0, 0}) == 1);
    REQUIRE(cells.count({12, 0, -1}) == 1);
    CHECK(cells.at({12, 0, -1})["entities"].size() == 2);

    // Loading a cell scene and adding the cell origin gives the original world position back
    Registry target;
    SceneLoadResult loaded = loadScene(target, reflection, cells.at({12, 0, -1}));
    REQUIRE(loaded);
    const glm::vec3 local = target.get<Transform>(loaded.entities[0]).position;
    const glm::dvec3 world = partition.cellOrigin({12, 0, -1}) + glm::dvec3(local);
    CHECK(world.x == doctest::Approx(1250.0));
    CHECK(world.z == doctest::Approx(-30.0));
    CHECK(target.get<Transform>(loaded.entities[1]).position == glm::vec3(-200.0f, 0.0f, 0.0f));
}

namespace {
    // Procedural cells: one marker entity at each cell's centre (cell-relative)
    std::optional<json::Value> markerCell(const CellCoord& cell, double cellSize) {
        if ((cell.x + cell.z) % 7 == 3) return std::nullopt; // Some cells are empty
        json::Value scene;
        scene.object()["format"] = "mge-scene";
        scene.object()["version"] = 1;
        json::Value entity;
        entity.object()["id"] = 0;
        entity.object()["components"].object()["Transform"].object()["position"] =
            json::Value::Array{cellSize * 0.5, 0.0, cellSize * 0.5};
        scene.object()["entities"].array().push_back(entity);
        return scene;
    }

    void walk50km(JobSystem* jobs) {
        Reflection reflection;
        registerCoreComponents(reflection);
        Registry registry;
        FloatingOrigin origin(512.0, 64.0);
        PartitionSettings settings;
        settings.cellSize = 200.0;
        settings.loadRadius = 400.0;
        settings.unloadRadius = 600.0;
        settings.maxLoadsPerUpdate = 2;
        CellStreamer streamer(
            registry, reflection, origin, settings,
            [cs = settings.cellSize](const CellCoord& c) { return markerCell(c, cs); }, jobs);
        const Entity player = registry.create();
        registry.add<Transform>(player);
        std::size_t maxEntities = 0;
        double worstError = 0.0;
        for (int i = 0; i <= 50000; i += 2) { // 50 km along +x in 2 m steps
            registry.get<Transform>(player).position.x += 2.0f;
            origin.update(registry, registry.get<Transform>(player).position);
            streamer.update(registry.get<Transform>(player).position);
            if (i % 1000 == 0) streamer.flush(registry.get<Transform>(player).position);
            const CellStreamer::Stats stats = streamer.stats();
            maxEntities = std::max(maxEntities, stats.entities);
            // Every streamed marker sits at its cell's centre, in world space, to within a millimetre
            registry.each<Transform>([&](Entity e, Transform& t) {
                if (e == player) return;
                const glm::dvec3 world = origin.toWorld(t.position);
                const CellCoord cell = streamer.partition().cellOf(world);
                const glm::dvec3 expected =
                    streamer.partition().cellOrigin(cell) + glm::dvec3(100.0, 0.0, 100.0);
                worstError = std::max(worstError, glm::length(world - expected));
            });
        }
        streamer.flush(registry.get<Transform>(player).position);
        const CellStreamer::Stats stats = streamer.stats();
        CHECK(origin.toWorld(registry.get<Transform>(player).position).x == doctest::Approx(50002.0));
        CHECK(glm::length(registry.get<Transform>(player).position) <= 513.0f);
        CHECK(worstError < 0.001);
        CHECK(maxEntities <= 30); // Bounded around the player, not growing along the walk
        CHECK(stats.unloaded > 200);
        CHECK(stats.loaded > 10);
        CHECK(stats.pending == 0);
    }
} // namespace

TEST_CASE("CellStreamer: walking 50 km streams cells around the player with bounded memory (synchronous)") {
    walk50km(nullptr);
}

TEST_CASE("CellStreamer: the same walk with loads on worker threads") {
    JobSystem jobs(2);
    walk50km(&jobs);
}
