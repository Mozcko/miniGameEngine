#include <doctest/doctest.h>

#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/Vehicle.h>
#include <mge/procgen/Heightfield.h>
#include <mge/procgen/Noise.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace mge;

namespace {
    std::shared_ptr<Heightfield> hills(const glm::ivec2& size, float spacing, const glm::vec3& origin,
                                       float height = 6.0f) {
        auto field = std::make_shared<Heightfield>(size, spacing, origin);
        const Noise noise(21);
        field->generate([&](float x, float z) {
            return height * noise.fbm(NoiseType::Simplex, x * 0.04f, z * 0.04f, {3, 1.0f});
        });
        return field;
    }

    // The same triangles in the same order, in a normal mesh
    MeshCollider asMesh(const Heightfield& field) {
        MeshCollider mesh;
        for (std::uint32_t t = 0; t < field.triangleCount(); ++t) {
            glm::vec3 a, b, c;
            field.corners(t, a, b, c);
            mesh.addTriangle(a + field.origin(), b + field.origin(), c + field.origin());
        }
        mesh.build();
        return mesh;
    }
} // namespace

TEST_CASE("Terrain: a heightfield collides like the mesh of its triangles (#525)") {
    const auto field = hills({41, 33}, 1.25f, {-20.0f, 2.0f, -15.0f});
    const MeshCollider terrain = MeshCollider::fromHeightfield(field);
    const MeshCollider mesh = asMesh(*field);
    REQUIRE(terrain.triangleCount() == mesh.triangleCount());
    CHECK(terrain.bounds().min == mesh.bounds().min);
    CHECK(terrain.bounds().max == mesh.bounds().max);
    int smooth = 0;
    for (std::uint32_t t = 0; t < mesh.triangleCount(); ++t) {
        REQUIRE(terrain.triangle(t).a == mesh.triangle(t).a);
        REQUIRE(glm::length(terrain.triangle(t).normal - mesh.triangle(t).normal) < 1e-5f);
        for (int e = 0; e < 3; ++e) {
            REQUIRE(terrain.neighbor(t, e) == mesh.neighbor(t, e));
            for (const bool front : {true, false}) {
                REQUIRE(terrain.isSharpEdge(t, e, front) == mesh.isSharpEdge(t, e, front));
                smooth += terrain.isSharpEdge(t, e, front) ? 0 : 1;
            }
        }
    }
    CHECK(smooth > 100);

    Pcg32 rng(4);
    const auto place = [&] {
        return glm::vec3(rng.nextFloat01() * 60.0f - 25.0f, rng.nextFloat01() * 12.0f - 4.0f,
                         rng.nextFloat01() * 50.0f - 20.0f);
    };
    std::vector<std::uint32_t> a, b;
    int touched = 0;
    for (int i = 0; i < 400; ++i) {
        const glm::vec3 p = place();
        const Aabb box = Aabb::fromCenterExtents(p, glm::vec3(rng.nextFloat01() * 4.0f, 1.0f, 1.5f));
        terrain.queryAabb(box, a);
        mesh.queryAabb(box, b);
        std::sort(b.begin(), b.end());
        std::sort(a.begin(), a.end());
        REQUIRE(a == b);

        const Capsule capsule{p, 0.4f, 1.8f};
        const glm::vec3 delta = (place() - p) * 0.2f;
        const ShapeCastHit onTerrain = terrain.capsuleCast(capsule, delta);
        const ShapeCastHit onMesh = mesh.capsuleCast(capsule, delta);
        REQUIRE(onTerrain.hit == onMesh.hit);
        REQUIRE(onTerrain.fraction == doctest::Approx(onMesh.fraction).epsilon(1e-4));
        std::vector<ShapeContact> contacts, expected;
        terrain.overlapSphere({p, 1.0f}, contacts);
        mesh.overlapSphere({p, 1.0f}, expected);
        REQUIRE(contacts.size() == expected.size());
        touched += contacts.empty() ? 0 : 1;
    }
    CHECK(touched > 20);
}

TEST_CASE("Terrain: a field and a mesh in one collider, and edits count at once (#525)") {
    const auto field = std::make_shared<Heightfield>(glm::ivec2(33), 1.0f, glm::vec3(-16.0f, 0.0f, -16.0f));
    // A bridge three meters over the ground
    MeshCollider collider = MeshCollider::fromMesh(
        primitives::plane(4.0f, 4.0f), glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 3.0f, 0.0f)));
    const std::size_t bridge = collider.triangleCount();
    collider.setHeightfield(field);
    CHECK(collider.triangleCount() == bridge + field->triangleCount());
    const auto down = [&](float x) { return collider.raycast(Ray({x, 10.0f, 0.2f}, {0, -1, 0}), 50.0f); };
    REQUIRE(down(0.3f));
    CHECK(down(0.3f)->point.y == doctest::Approx(3.0f));
    CHECK(down(0.3f)->triangleIndex < bridge);
    REQUIRE(down(5.3f));
    CHECK(down(5.3f)->point.y == doctest::Approx(0.0f));
    CHECK(down(5.3f)->triangleIndex >= bridge);
    std::vector<std::uint32_t> found;
    collider.queryAabb(Aabb({0.1f, -1.0f, 0.1f}, {0.2f, 4.0f, 0.2f}), found);
    CHECK(std::any_of(found.begin(), found.end(), [&](std::uint32_t t) { return t < bridge; }));
    CHECK(std::any_of(found.begin(), found.end(), [&](std::uint32_t t) { return t >= bridge; }));

    field->raise({5.0f, 0.0f}, 3.0f, 2.0f);
    CHECK(collider.raycast(Ray({5.0f, 10.0f, 0.0f}, {0, -1, 0}), 50.0f)->point.y == doctest::Approx(2.0f));
    CHECK(collider.bounds().max.y == doctest::Approx(3.0f));
    field->set(32, 32, 9.0f);
    CHECK(collider.bounds().max.y == doctest::Approx(9.0f));
}

TEST_CASE("Terrain: a character walks over hills and stays on the ground (#525)") {
    const auto field = hills({129, 129}, 1.0f, {-64.0f, 0.0f, -64.0f}, 5.0f);
    const MeshCollider collider = MeshCollider::fromHeightfield(field);
    CapsuleCharacterController walker;
    glm::vec3 feet(-50.0f, field->height(-50.0f, 10.0f) + 0.5f, 10.0f);
    walker.yaw = 0.0f; // Along +X
    for (int i = 0; i < 30; ++i) feet = stepCapsuleCharacter(walker, feet, 1.0f / 60.0f, collider);
    REQUIRE(walker.grounded);
    int inAir = 0;
    for (int i = 0; i < 1200; ++i) {
        walker.input.moveForward = 1.0f;
        feet = stepCapsuleCharacter(walker, feet, 1.0f / 60.0f, collider);
        inAir += walker.grounded ? 0 : 1;
        // A capsule on a slope touches it beside its feet, so these are a bit over the ground
        REQUIRE(feet.y > field->height(feet.x, feet.z) - 0.02f);
        REQUIRE(feet.y < field->height(feet.x, feet.z) + 0.35f);
    }
    CHECK(feet.x > 20.0f);
    CHECK(inAir < 20);
}

TEST_CASE("Terrain: a character isn't held back between slopes that it can climb (#525)") {
    const auto field = hills({129, 129}, 1.0f, {-64.0f, 0.0f, -64.0f}, 4.0f);
    const MeshCollider collider = MeshCollider::fromHeightfield(field);
    float steepest = 1.0f;
    for (std::uint32_t t = 0; t < collider.triangleCount(); ++t)
        steepest = std::min(steepest, collider.triangle(t).normal.y);
    REQUIRE(steepest > std::cos(glm::radians(44.0f)));
    Pcg32 rng(8);
    for (int i = 0; i < 60; ++i) {
        CapsuleCharacterController walker;
        walker.yaw = float(i) * 6.0f;
        const glm::vec2 from(rng.nextFloat01() * 80.0f - 40.0f, rng.nextFloat01() * 80.0f - 40.0f);
        glm::vec3 feet(from.x, field->height(from.x, from.y) + 0.3f, from.y);
        for (int k = 0; k < 20; ++k) feet = stepCapsuleCharacter(walker, feet, 1.0f / 60.0f, collider);
        const glm::vec3 start = feet;
        for (int k = 0; k < 180; ++k) {
            walker.input.moveForward = 1.0f;
            feet = stepCapsuleCharacter(walker, feet, 1.0f / 60.0f, collider);
        }
        CAPTURE(walker.yaw);
        CHECK(glm::dot(feet - start, walker.flatForward()) > 3.0f * walker.walkSpeed * 0.75f);
        CHECK(std::abs(glm::dot(feet - start, walker.right())) < 1.0f);
    }
}

TEST_CASE("Terrain: bodies roll downhill, rest in a hollow, and a car drives on it (#525)") {
    const auto field = std::make_shared<Heightfield>(glm::ivec2(65), 1.0f, glm::vec3(-32.0f, 0.0f, -32.0f));
    field->generate([](float x, float z) { return (x * x + z * z) * 0.01f; }); // A bowl
    Registry registry;
    const Entity ground = registry.create();
    registry.add<Transform>(ground, Transform{});
    registry.add<RigidBody>(
        ground, RigidBody::staticMesh(std::make_shared<MeshCollider>(MeshCollider::fromHeightfield(field))));
    std::vector<Entity> bodies;
    for (int i = 0; i < 9; ++i) {
        const Entity e = registry.create();
        const glm::vec2 at(float(i % 3 - 1) * 8.0f, float(i / 3 - 1) * 8.0f);
        Transform t;
        t.position = {at.x, field->height(at.x, at.y) + 1.5f, at.y};
        registry.add<Transform>(e, t);
        registry.add<RigidBody>(e, i % 2 == 0 ? RigidBody::sphere(0.5f, 2.0f)
                                              : RigidBody::box(glm::vec3(0.4f), 2.0f));
        bodies.push_back(e);
    }
    const Entity car = registry.create();
    registry.add<Transform>(car, Transform{{0.0f, field->height(0.0f, 25.0f) + 1.0f, 25.0f}});
    registry.add<RigidBody>(car, RigidBody::box({0.9f, 0.35f, 2.0f}, 1200.0f));
    registry.add<Vehicle>(car, Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f));
    registry.get<Vehicle>(car).brake = 1.0f;
    PhysicsWorld physics;
    for (int i = 0; i < 600; ++i) {
        physics.step(registry, 1.0f / 60.0f);
        for (const Entity e : bodies) {
            const glm::vec3 p = registry.get<Transform>(e).position;
            REQUIRE(p.y > field->height(p.x, p.z) + 0.2f);
        }
    }
    // The balls are together at the bottom
    for (std::size_t i = 0; i < bodies.size(); i += 2) {
        const glm::vec3 p = registry.get<Transform>(bodies[i]).position;
        CHECK(glm::length(glm::vec2(p.x, p.z)) < 6.0f);
    }
    // The brakes held the car on the slope; now it drives on, out of the bowl
    CHECK(registry.get<Transform>(car).position.z == doctest::Approx(25.0f).epsilon(0.04));
    registry.get<Vehicle>(car).brake = 0.0f;
    registry.get<Vehicle>(car).throttle = 1.0f;
    registry.get<Vehicle>(car).steer = 0.0f;
    float nearest = 25.0f;
    for (int i = 0; i < 240 && nearest > -20.0f; ++i) {
        physics.step(registry, 1.0f / 60.0f);
        const glm::vec3 p = registry.get<Transform>(car).position;
        REQUIRE(p.y > field->height(p.x, p.z) + 0.1f);
        nearest = std::min(nearest, p.z);
    }
    CHECK(nearest < 5.0f);
}
