#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/math/Lod.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/core/serial/Reflection.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace mge;

TEST_CASE("Lod: screen size shrinks with distance and saturates inside the bounds (#367)") {
    const float fov = glm::radians(60.0f);
    const float closeSize = lodScreenSize(1.0f, 5.0f, fov);
    const float farSize = lodScreenSize(1.0f, 10.0f, fov);
    CHECK(closeSize == doctest::Approx(farSize * 2.0f));
    CHECK(closeSize == doctest::Approx(1.0f / (5.0f * std::tan(fov * 0.5f))));
    CHECK(lodScreenSize(1.0f, 0.5f, fov) >= 1000.0f);
    CHECK(lodScreenSize(0.0f, 5.0f, fov) == 0.0f);
}

TEST_CASE("Lod: selectLod picks levels by threshold, with hysteresis and culling (#367)") {
    LodGroup group;
    group.screenSizes = {0.5f, 0.2f, 0.0f};
    group.hysteresis = 0.1f;
    group.cullScreenSize = 0.05f;

    group.current = 0;
    CHECK(selectLod(group, 0.8f) == 0);
    CHECK(selectLod(group, 0.47f) == 0); // Within the hysteresis band: stays
    CHECK(selectLod(group, 0.4f) == 1);
    CHECK(selectLod(group, 0.1f) == 2);
    CHECK(selectLod(group, 0.02f) == -1);

    group.current = 1;
    CHECK(selectLod(group, 0.52f) == 1); // Must exceed 0.55 to return to level 0
    CHECK(selectLod(group, 0.6f) == 0);
    CHECK(selectLod(group, 0.19f) == 1); // Keeps level 1 down to 0.18
    CHECK(selectLod(group, 0.17f) == 2);

    group.current = -1;
    CHECK(selectLod(group, 0.052f) == -1); // Must exceed 0.055 to reappear
    CHECK(selectLod(group, 0.06f) == 2);

    LodGroup single;
    CHECK(selectLod(single, 0.001f) == 0);
}

TEST_CASE("Lod: updateLodGroups follows the camera and is reflected (#367)") {
    Registry registry;
    const Entity e = registry.create();
    registry.add<WorldTransform>(e, WorldTransform{glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -10))});
    LodGroup group;
    group.screenSizes = {0.3f, 0.1f, 0.0f};
    group.radius = 1.0f;
    registry.add<LodGroup>(e, group);
    const float fov = glm::radians(60.0f);

    CHECK(updateLodGroups(registry, glm::vec3(0, 0, -8), fov) == 0); // 2 units away: level 0
    CHECK(registry.get<LodGroup>(e).current == 0);
    CHECK(updateLodGroups(registry, glm::vec3(0, 0, 0), fov) == 1); // size ≈ 0.17
    CHECK(registry.get<LodGroup>(e).current == 1);
    CHECK(updateLodGroups(registry, glm::vec3(0, 0, 40), fov) == 1); // size ≈ 0.035
    CHECK(registry.get<LodGroup>(e).current == 2);
    CHECK(updateLodGroups(registry, glm::vec3(0, 0, 0), fov, 0.25f) == 0); // Bias: still coarse
    CHECK(registry.get<LodGroup>(e).current == 2);

    Reflection reflection;
    registerCoreComponents(reflection);
    CHECK(reflection.find("LodGroup") != nullptr);
}

namespace {
    glm::mat4 testViewProjection() {
        return glm::perspectiveRH_ZO(glm::radians(60.0f), 2.0f, 0.1f, 100.0f) *
               glm::lookAt(glm::vec3(0, 1, 5), glm::vec3(0, 1, 0), glm::vec3(0, 1, 0));
    }
}

TEST_CASE("OcclusionBuffer: a wall hides what is behind it, nothing else (#367)") {
    OcclusionBuffer occlusion(128, 64);
    occlusion.begin(testViewProjection());
    // Wall 4 wide, 3 tall at z = 0
    occlusion.addOccluder(Aabb({-2.0f, 0.0f, -0.1f}, {2.0f, 3.0f, 0.1f}));
    occlusion.finish();
    CHECK(occlusion.stats().occluderTriangles >= 12);

    CHECK_FALSE(occlusion.isVisible(Aabb({-0.5f, 0.5f, -3.0f}, {0.5f, 1.5f, -2.0f}))); // Behind
    CHECK(occlusion.isVisible(Aabb({-0.5f, 0.5f, 1.0f}, {0.5f, 1.5f, 2.0f})));         // In front
    CHECK(occlusion.isVisible(Aabb({5.0f, 0.5f, -3.0f}, {6.0f, 1.5f, -2.0f})));        // Beside
    CHECK(occlusion.isVisible(Aabb({-0.5f, 4.0f, -3.0f}, {0.5f, 6.0f, -2.0f})));       // Pokes out above
    CHECK(occlusion.isVisible(Aabb({-1.0f, 0.0f, 4.0f}, {1.0f, 2.0f, 6.0f}))); // Crosses the near plane
    CHECK_FALSE(occlusion.isVisible(Sphere{{0.0f, 1.5f, -8.0f}, 0.5f}));
    // A box partly behind the wall's edge stays visible
    CHECK(occlusion.isVisible(Aabb({1.5f, 0.5f, -3.0f}, {3.5f, 1.5f, -2.0f})));
    // Transformed local box
    CHECK_FALSE(occlusion.isVisible(Aabb({-0.2f, -0.2f, -0.2f}, {0.2f, 0.2f, 0.2f}),
                                    glm::translate(glm::mat4(1.0f), {0, 1, -4})));
    CHECK(occlusion.stats().culled == 3);

    // Empty buffer: everything visible
    occlusion.begin(testViewProjection());
    occlusion.finish();
    CHECK(occlusion.isVisible(Aabb({-0.5f, 0.5f, -3.0f}, {0.5f, 1.5f, -2.0f})));
}

TEST_CASE("OcclusionBuffer: the pyramid never hides more than full resolution (#367)") {
    OcclusionBuffer pyramid(128, 64);
    OcclusionBuffer flat(128, 64);
    for (OcclusionBuffer* o : {&pyramid, &flat}) {
        o->begin(testViewProjection());
        for (int i = 0; i < 5; ++i)
            o->addOccluder(Aabb({-4.0f + 1.7f * float(i), 0.0f, -1.0f - float(i % 2)},
                                {-3.0f + 1.7f * float(i), 2.5f, -0.8f - float(i % 2)}));
    }
    pyramid.finish(); // flat stays without a pyramid: tests read level 0
    int hidden = 0;
    for (int x = -6; x <= 6; ++x)
        for (int z = -12; z <= -3; ++z) {
            const Aabb box({float(x) * 0.6f - 0.2f, 0.3f, float(z)},
                           {float(x) * 0.6f + 0.2f, 0.9f, float(z) + 0.4f});
            const bool coarse = pyramid.isVisible(box);
            const bool fine = flat.isVisible(box);
            if (!coarse) {
                CHECK_FALSE(fine);
                ++hidden;
            }
        }
    CHECK(hidden > 10);
}
