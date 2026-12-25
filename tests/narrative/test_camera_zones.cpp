// Framed room cameras (#411): zone priorities, border hysteresis, blends and movement latching across cuts
#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/narrative/CameraZone.h>
#include <mge/narrative/MovementLatch.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CollisionWorld.h>

#include <cmath>

using namespace mge;
using namespace mge::narrative;

namespace {
    struct Room {
        Registry registry;
        CollisionWorld collision;
        Entity camera;

        Room() {
            camera = registry.create();
            registry.add<Transform>(camera);
            registry.add<Camera>(camera);
        }

        Entity zone(const glm::vec3& centre, const glm::vec3& halfExtents, int priority, const glm::vec3& eye,
                    ShotTransition transition = ShotTransition::Cut) {
            const Entity e = registry.create();
            Transform t;
            t.position = centre;
            registry.add<Transform>(e, t);
            registry.add<Collider>(e, Collider::box(halfExtents, true));
            CameraZone z;
            z.priority = priority;
            z.position = eye;
            z.target = centre;
            z.transition = transition;
            registry.add<CameraZone>(e, z);
            collision.syncFromRegistry(registry);
            return e;
        }
    };

    bool near(const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f) {
        return glm::length(a - b) < eps;
    }
} // namespace

TEST_CASE("CameraZone: overlapping zones pick the highest priority and write the camera (#411)") {
    Room room;
    const Entity hall = room.zone({0, 1, 0}, {5, 2, 5}, 0, {0, 3, 8});
    const Entity alcove = room.zone({3, 1, 0}, {1, 2, 1}, 5, {3, 3, 3});
    CameraZoneDirector director;

    CHECK(director.update(room.registry, room.collision, {0, 0.5f, 0}, room.camera, 1.0f / 60));
    CHECK(director.activeZone() == hall);
    CHECK(director.cutThisFrame());
    CHECK(near(room.registry.get<Transform>(room.camera).position, {0, 3, 8}));
    // The camera looks at the zone's target
    const Transform& cam = room.registry.get<Transform>(room.camera);
    const glm::vec3 forward = cam.rotation * glm::vec3(0, 0, -1);
    CHECK(near(forward, glm::normalize(glm::vec3(0, 1, 0) - glm::vec3(0, 3, 8))));

    for (int i = 0; i < 30; ++i)
        director.update(room.registry, room.collision, {3, 0.5f, 0}, room.camera, 1.0f / 60);
    CHECK(director.activeZone() == alcove); // Higher priority wins inside the overlap
    CHECK(near(room.registry.get<Transform>(room.camera).position, {3, 3, 3}));

    // Leaving the alcove (beyond its margin) returns to the hall
    director.update(room.registry, room.collision, {0, 0.5f, 0}, room.camera, 1.0f / 60);
    CHECK(director.activeZone() == hall);

    // Outside every zone the last shot stays
    director.update(room.registry, room.collision, {20, 0.5f, 0}, room.camera, 1.0f / 60);
    CHECK(director.activeZone() == hall);
}

TEST_CASE("CameraZone: walking along a border does not flicker between zones (#411)") {
    Room room;
    const Entity left = room.zone({-2, 1, 0}, {2, 2, 2}, 0, {-2, 3, 5});
    const Entity right = room.zone({2, 1, 0}, {2, 2, 2}, 0, {2, 3, 5});
    CameraZoneDirector director;
    director.update(room.registry, room.collision, {-1, 0.5f, 0}, room.camera, 1.0f / 60);
    REQUIRE(director.activeZone() == left);

    // Jitter ±0.2 around the shared border at x = 0 (exit margin 0.35): no cuts
    int changes = 0;
    for (int i = 0; i < 120; ++i) {
        const float x = (i % 2 == 0) ? 0.2f : -0.2f;
        if (director.update(room.registry, room.collision, {x, 0.5f, 0}, room.camera, 1.0f / 60)) ++changes;
    }
    CHECK(changes == 0);
    CHECK(director.activeZone() == left);

    // Walking clearly into the right zone switches once
    for (int i = 0; i < 10; ++i)
        if (director.update(room.registry, room.collision, {0.2f + 0.1f * float(i), 0.5f, 0}, room.camera,
                            1.0f / 60))
            ++changes;
    CHECK(changes == 1);
    CHECK(director.activeZone() == right);
}

TEST_CASE("CameraZone: blend transitions ease into the new shot (#411)") {
    Room room;
    room.zone({-2, 1, 0}, {2, 2, 2}, 0, {-2, 3, 5});
    const Entity right = room.zone({4, 1, 0}, {2, 2, 2}, 0, {4, 3, 5}, ShotTransition::Blend);
    room.registry.get<CameraZone>(right).blendSeconds = 0.5f;
    CameraZoneDirector director;
    director.update(room.registry, room.collision, {-2, 0.5f, 0}, room.camera, 0.1f);
    director.update(room.registry, room.collision, {4, 0.5f, 0}, room.camera, 0.0f);
    CHECK(director.activeZone() == right);
    CHECK_FALSE(director.cutThisFrame());
    CHECK(director.blendProgress() == doctest::Approx(0.0f));
    director.update(room.registry, room.collision, {4, 0.5f, 0}, room.camera, 0.25f);
    const float midX = room.registry.get<Transform>(room.camera).position.x;
    CHECK(midX > -2.0f);
    CHECK(midX < 4.0f);
    director.update(room.registry, room.collision, {4, 0.5f, 0}, room.camera, 0.3f);
    CHECK(director.blendProgress() == doctest::Approx(1.0f));
    CHECK(near(room.registry.get<Transform>(room.camera).position, {4, 3, 5}));
}

TEST_CASE("MovementLatch: holding forward across a 180-degree cut keeps the travel direction (#411)") {
    MovementLatch latch;
    const glm::quat facingNorth = lookRotation({0, 2, 5}, {0, 2, 0});  // Camera looks along −Z
    const glm::quat facingSouth = lookRotation({0, 2, -5}, {0, 2, 0}); // Reverse shot: looks along +Z

    glm::vec3 move = latch.update({0, 1}, facingNorth, false);
    CHECK(near(move, {0, 0, -1}));
    move = latch.update({0, 1}, facingSouth, true); // Cut while W is held
    CHECK(latch.latched());
    CHECK(near(move, {0, 0, -1}));
    for (int i = 0; i < 60; ++i) move = latch.update({0, 1}, facingSouth, false);
    CHECK(near(move, {0, 0, -1}));

    // Small re-aims keep the latch, turning past 45° picks up the new camera
    move = latch.update(glm::normalize(glm::vec2(0.3f, 1.0f)), facingSouth, false);
    CHECK(latch.latched());
    move = latch.update({1, 0}, facingSouth, false);
    CHECK_FALSE(latch.latched());
    CHECK(near(move, {-1, 0, 0})); // Right on screen for a camera looking along +Z

    // Releasing and pressing W again walks towards the new camera's forward
    latch.update({0, 0}, facingSouth, false);
    move = latch.update({0, 1}, facingSouth, false);
    CHECK(near(move, {0, 0, 1}));
    // A cut with no input held does not latch
    latch.update({0, 0}, facingNorth, true);
    CHECK_FALSE(latch.latched());
}

TEST_CASE("MovementLatch: world moves map onto a capsule character's input (#411)") {
    CapsuleCharacterController controller;
    controller.yaw = -90.0f; // Facing −Z
    CharacterInput input;
    setWorldMove(controller, {0, 0, -1}, input);
    CHECK(input.moveForward == doctest::Approx(1.0f));
    CHECK(input.moveRight == doctest::Approx(0.0f).epsilon(1e-5));
    setWorldMove(controller, {1, 0, 0}, input);
    CHECK(input.moveRight == doctest::Approx(1.0f));
}
