#include <doctest/doctest.h>

#include <mge/core/Decals.h>
#include <mge/core/ecs/World.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>

#include <glm/gtc/matrix_transform.hpp>

#include <vector>

using namespace mge;

namespace {
    Decal named(const char* material, std::int32_t order = 0) {
        Decal decal;
        decal.material = material;
        decal.order = order;
        return decal;
    }

    glm::vec3 inBox(const PlacedDecal& decal, const glm::vec3& world) {
        return glm::vec3(decal.toBox * glm::vec4(world, 1.0f));
    }
} // namespace

TEST_CASE("Decals: decalTransform faces along the normal, upright on walls (#524)") {
    const glm::vec3 normals[] = {{0, 0, 1}, {1, 0, 0},  {0, 0, -3},
                                 {0, 1, 0}, {0, -1, 0}, {0.3f, 0.5f, -0.2f}};
    for (const glm::vec3& normal : normals) {
        const Transform t = decalTransform({1, 2, 3}, normal);
        CHECK(t.position == glm::vec3(1, 2, 3));
        const glm::vec3 out = t.rotation * glm::vec3(0, 0, 1);
        CHECK(glm::length(out - glm::normalize(normal)) < 1e-5f);
        const glm::vec3 up = t.rotation * glm::vec3(0, 1, 0);
        if (glm::abs(normal.y) < 0.9f) {
            CHECK(up.y > 0.1f);
        } else {
            CHECK(glm::length(up - glm::vec3(0, 0, -1)) < 1e-5f);
        }
    }
    const Transform quarter = decalTransform({}, {0, 0, 1}, 90.0f);
    CHECK(glm::length(quarter.rotation * glm::vec3(1, 0, 0) - glm::vec3(0, 1, 0)) < 1e-5f);
    CHECK(decalTransform({}, glm::vec3(0.0f)).rotation == decalTransform({}, {0, 0, 1}).rotation);
}

TEST_CASE("Decals: gatherDecals finds the boxes, in the order in which they cover each other (#524)") {
    Registry registry;
    Decal sign = named("sign", 1);
    sign.size = {2.0f, 1.0f, 0.5f};
    const Entity top = placeDecal(registry, sign, {5, 0, 0}, {1, 0, 0});
    Decal old = named("old");
    old.age = 3.0f;
    placeDecal(registry, named("new"), {}, {0, 1, 0});
    placeDecal(registry, old, {}, {0, 1, 0});
    Decal hidden = named("hidden");
    hidden.enabled = false;
    placeDecal(registry, hidden, {}, {0, 1, 0});
    hidden = named("clear");
    hidden.color.a = 0.0f;
    placeDecal(registry, hidden, {}, {0, 1, 0});
    hidden = named("flat");
    hidden.size.z = 0.0f;
    placeDecal(registry, hidden, {}, {0, 1, 0});

    std::vector<PlacedDecal> decals;
    gatherDecals(registry, decals);
    REQUIRE(decals.size() == 3);
    CHECK(decals[0].material == "old");
    CHECK(decals[1].material == "new");
    CHECK(decals[2].material == "sign");
    CHECK(decals[2].radius == doctest::Approx(0.5f * glm::length(sign.size)));
    // Its right is along −Z there, and its depth along x
    CHECK(glm::length(inBox(decals[2], {5.25f, 0.5f, -1.0f}) - glm::vec3(0.5f)) < 1e-5f);

    // WorldTransform wins when present, with its scale
    registry.add<WorldTransform>(top).matrix =
        glm::scale(glm::translate(glm::mat4(1.0f), {0, 9, 0}), glm::vec3(2.0f));
    gatherDecals(registry, decals);
    CHECK(decals[2].center == glm::vec3(0, 9, 0));
    CHECK(glm::length(inBox(decals[2], {2.0f, 10.0f, 0.5f}) - glm::vec3(0.5f)) < 1e-5f);
}

TEST_CASE("Decals: they fade out at the end of their lifetime (#524)") {
    World world;
    addDecalSystem(world);
    Registry& registry = world.registry();
    Decal shot = named("hole");
    shot.lifetime = 4.0f;
    shot.fade = 2.0f;
    const Entity e = placeDecal(registry, shot, {}, {0, 1, 0});
    const Entity forever = placeDecal(registry, named("sign"), {}, {0, 1, 0});
    std::vector<PlacedDecal> decals;
    world.run(SystemPhase::Update, 1.0f);
    gatherDecals(registry, decals);
    REQUIRE(decals.size() == 2);
    CHECK(decals[0].color.a == 1.0f);
    world.run(SystemPhase::Update, 2.0f);
    gatherDecals(registry, decals);
    CHECK(decals[0].color.a == doctest::Approx(0.5f));
    world.run(SystemPhase::Update, 1.0f);
    CHECK_FALSE(registry.valid(e));
    CHECK(registry.get<Decal>(forever).age == doctest::Approx(4.0f));
}

TEST_CASE("Decals: scenes keep them (#524)") {
    Reflection reflection;
    registerCoreComponents(reflection);
    Registry registry;
    Decal decal = named("blood", -2);
    decal.color = {1.0f, 0.5f, 0.25f, 0.75f};
    decal.lifetime = 30.0f;
    placeDecal(registry, decal, {1, 0, 2}, {0, 1, 0});
    Registry loaded;
    REQUIRE(loadScene(loaded, reflection, saveScene(registry, reflection)));
    std::vector<PlacedDecal> before, after;
    gatherDecals(registry, before);
    gatherDecals(loaded, after);
    REQUIRE(after.size() == 1);
    CHECK(after[0].material == "blood");
    CHECK(after[0].order == -2);
    CHECK(after[0].color == before[0].color);
    CHECK(after[0].toBox == before[0].toBox);
}
