#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/MeshCollider.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace mge;

namespace {
    void addBox(MeshCollider& collider, const glm::vec3& center, const glm::vec3& size,
                float rollDegrees = 0.0f) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), center);
        m = glm::rotate(m, glm::radians(rollDegrees), glm::vec3(0.0f, 0.0f, 1.0f));
        collider.addMesh(primitives::box(size), m);
    }

    // A small "torture" level: floor, 30° and 60° ramps, a staircase, a thin wall, a 90° corner, a low
    // ceiling, and walls around it all so the character stays inside
    MeshCollider buildTortureLevel() {
        MeshCollider level;
        addBox(level, {0.0f, -0.5f, 0.0f}, {40.0f, 1.0f, 40.0f});       // Floor, top at y = 0
        addBox(level, {6.0f, 0.5f, -6.0f}, {6.0f, 0.4f, 3.0f}, 30.0f);  // Walkable ramp
        addBox(level, {-6.0f, 1.0f, -6.0f}, {5.0f, 0.4f, 3.0f}, 60.0f); // Too steep: slides
        for (int i = 0; i < 6; ++i) {                                   // Stairs, 0.3 m steps
            const float h = 0.3f * static_cast<float>(i + 1);
            addBox(level, {-6.0f + 0.6f * static_cast<float>(i), h * 0.5f, 6.0f}, {0.6f, h, 3.0f});
        }
        addBox(level, {4.0f, 1.5f, 4.0f}, {0.1f, 3.0f, 4.0f});    // Thin wall
        addBox(level, {8.0f, 1.5f, 8.0f}, {4.0f, 3.0f, 0.5f});    // Corner, part 1
        addBox(level, {10.0f, 1.5f, 6.0f}, {0.5f, 3.0f, 4.0f});   // Corner, part 2
        addBox(level, {0.0f, 1.45f, -12.0f}, {6.0f, 0.3f, 4.0f}); // Low ceiling (bottom at y = 1.3)
        addBox(level, {0.0f, 2.0f, 15.0f}, {32.0f, 4.0f, 1.0f});  // Outer walls
        addBox(level, {0.0f, 2.0f, -15.0f}, {32.0f, 4.0f, 1.0f});
        addBox(level, {15.0f, 2.0f, 0.0f}, {1.0f, 4.0f, 32.0f});
        addBox(level, {-15.0f, 2.0f, 0.0f}, {1.0f, 4.0f, 32.0f});
        level.build();
        return level;
    }

    float maxPenetration(const MeshCollider& level, const Capsule& capsule) {
        std::vector<ShapeContact> contacts;
        level.overlapCapsule(capsule, contacts);
        float worst = 0.0f;
        for (const ShapeContact& c : contacts) worst = std::max(worst, c.penetration);
        return worst;
    }
}

TEST_CASE("capsule fuzz: 10,000 random steps never end inside the geometry") {
    const MeshCollider level = buildTortureLevel();
    CapsuleCharacterController controller;
    glm::vec3 feet(0.0f, 0.05f, 0.0f);
    controller.previousPosition = feet;

    constexpr std::uint32_t kSeed = 20261209u;
    Pcg32 rng(kSeed, 1u);
    // Penetration allowed: the controller keeps a 1e-3 skin; a little extra covers float rounding
    constexpr float kTolerance = 5e-3f;
    float worstSeen = 0.0f;
    float distance = 0.0f;
    float minX = 0.0f, maxX = 0.0f, minZ = 0.0f, maxZ = 0.0f, maxY = 0.0f;
    int touchingSteps = 0;

    for (int step = 0; step < 10000; ++step) {
        if (step % 30 == 0) { // New "player intent" every half second or so
            controller.input.moveForward = rng.nextFloat01() * 2.0f - 1.0f;
            controller.input.moveRight = rng.nextFloat01() * 2.0f - 1.0f;
            controller.input.sprint = rng.nextFloat01() < 0.3f;
            controller.look(rng.nextFloat01() * 360.0f - 180.0f, 0.0f);
        }
        controller.input.jump = rng.nextFloat01() < 0.02f;
        const float dt = 1.0f / 240.0f + rng.nextFloat01() * (1.0f / 30.0f - 1.0f / 240.0f);

        const glm::vec3 before = feet;
        feet = stepCapsuleCharacter(controller, feet, dt, level);
        distance += glm::length(feet - before);
        minX = std::min(minX, feet.x);
        maxX = std::max(maxX, feet.x);
        minZ = std::min(minZ, feet.z);
        maxZ = std::max(maxZ, feet.z);
        maxY = std::max(maxY, feet.y);
        std::vector<ShapeContact> near;
        if (level.overlapCapsule(controller.capsule(feet), near, 0.05f)) ++touchingSteps;

        const bool finite = std::isfinite(feet.x) && std::isfinite(feet.y) && std::isfinite(feet.z);
        const float penetration = finite ? maxPenetration(level, controller.capsule(feet)) : 0.0f;
        worstSeen = std::max(worstSeen, penetration);
        if (!finite || penetration > kTolerance || feet.y < -0.5f) {
            // Everything needed to reproduce the failure
            FAIL_CHECK("seed " << kSeed << ", step " << step << ", feet (" << feet.x << ", " << feet.y << ", "
                               << feet.z << "), penetration " << penetration);
            break;
        }
    }
    MESSAGE("worst penetration " << worstSeen << ", travelled " << distance << " m, x [" << minX << ", "
                                 << maxX << "], z [" << minZ << ", " << maxZ << "], max height " << maxY
                                 << ", steps touching " << touchingSteps);
    // The run actually explores the level and keeps touching geometry (otherwise the check proves nothing)
    CHECK(distance > 100.0f);
    CHECK(maxX - minX > 8.0f);
    CHECK(maxZ - minZ > 8.0f);
    CHECK(touchingSteps > 5000);
}

TEST_CASE("capsule fuzz: the penetration check detects a capsule inside a wall") {
    const MeshCollider level = buildTortureLevel();
    // Feet 0.2 m into the thin wall at x = 4 (half-thickness 0.05): the capsule (radius 0.35) overlaps it
    const Capsule inside{{4.0f, 0.0f, 4.0f}, 0.35f, 1.8f};
    CHECK(maxPenetration(level, inside) > 0.1f);
}
