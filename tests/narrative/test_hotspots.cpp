// Room hotspots and close-up prop inspection (#414): props behind walls (from the framed camera) never
// prompt, rotated props are picked on their exact surface
#include <doctest/doctest.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/narrative/Hotspot.h>
#include <mge/narrative/PropInspect.h>
#include <mge/physics/CollisionWorld.h>
#include <mge/physics/MeshCollider.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using namespace mge::narrative;

namespace {
    Entity addHotspot(Registry& registry, const char* id, const glm::vec3& position, float radius = 2.0f) {
        const Entity e = registry.create();
        Transform t;
        t.position = position;
        registry.add<Transform>(e, t);
        Hotspot h;
        h.id = id;
        h.interactRadius = radius;
        registry.add<Hotspot>(e, h);
        return e;
    }

    Entity addWall(Registry& registry, const glm::vec3& centre, const glm::vec3& halfExtents) {
        const Entity e = registry.create();
        Transform t;
        t.position = centre;
        registry.add<Transform>(e, t);
        registry.add<Collider>(e, Collider::box(halfExtents));
        return e;
    }

    const HotspotCandidate& candidate(const HotspotSelection& s, Entity e) {
        for (const HotspotCandidate& c : s.candidates)
            if (c.entity == e) return c;
        FAIL("no candidate");
        return s.candidates.front();
    }
} // namespace

TEST_CASE("Hotspot: proximity and facing gate, then the framed camera's line of sight (#414)") {
    Registry registry;
    CollisionWorld collision;
    // Player at the origin facing −Z. Desk in front; safe behind a pillar as seen from the corner camera;
    // lamp behind the player
    const Entity desk = addHotspot(registry, "desk", {0.3f, 1.0f, -1.2f});
    const Entity safe = addHotspot(registry, "safe", {-1.0f, 1.0f, -1.0f});
    const Entity lamp = addHotspot(registry, "lamp", {0.0f, 1.0f, 1.0f});
    const Entity far = addHotspot(registry, "window", {0.0f, 1.0f, -6.0f});
    const Entity pillar = addWall(registry, {-2.0f, 1.0f, 1.0f}, {0.3f, 2.0f, 0.3f});
    collision.syncFromRegistry(registry);

    HotspotQuery query;
    query.playerPosition = {0, 1, 0};
    query.playerForward = {0, 0, -1};
    query.cameraPosition = {-3.0f, 1.0f, 3.0f}; // Corner camera: the pillar is between it and the safe
    const HotspotSelection s = selectHotspot(registry, collision, query);
    CHECK(s.entity == desk);
    CHECK(candidate(s, safe).rejection == HotspotRejection::Occluded);
    CHECK(candidate(s, safe).occluder == pillar);
    CHECK(candidate(s, lamp).rejection == HotspotRejection::OutsideFacingCone);
    CHECK(candidate(s, far).rejection == HotspotRejection::TooFar);
    CHECK(std::string(rejectionName(HotspotRejection::Occluded)) == "occluded");

    // From another framing the safe is visible; it is closer to the player's facing… priority decides
    registry.get<Hotspot>(safe).priority = 1;
    query.cameraPosition = {0.0f, 2.5f, 2.5f};
    HotspotSelection s2 = selectHotspot(registry, collision, query);
    CHECK(s2.entity == safe);
    // A wall the anchor sits against (the safe's own collider) doesn't hide it
    registry.add<Collider>(safe, Collider::box({0.3f, 0.3f, 0.3f}));
    collision.syncFromRegistry(registry);
    s2 = selectHotspot(registry, collision, query);
    CHECK(s2.entity == safe);
    // Disabled hotspots never prompt
    registry.get<Hotspot>(safe).enabled = false;
    registry.get<Hotspot>(desk).enabled = false;
    s2 = selectHotspot(registry, collision, query);
    CHECK(s2.entity == kNullEntity);
    CHECK(candidate(s2, desk).rejection == HotspotRejection::Disabled);
}

TEST_CASE("Hotspot: prompt anchors project to the screen like ui::worldToScreen (#414)") {
    const glm::mat4 viewProjection = glm::perspectiveRH_ZO(glm::radians(60.0f), 2.0f, 0.1f, 100.0f) *
                                     glm::lookAt(glm::vec3(0), glm::vec3(0, 0, -1), glm::vec3(0, 1, 0));
    const std::optional<glm::vec2> centre = projectToScreen({0, 0, -5}, viewProjection, {800, 400});
    REQUIRE(centre);
    CHECK(centre->x == doctest::Approx(400.0f));
    CHECK(centre->y == doctest::Approx(200.0f));
    CHECK_FALSE(projectToScreen({0, 0, 5}, viewProjection, {800, 400}));       // Behind
    CHECK_FALSE(projectToScreen({50, 0, -5}, viewProjection, {800, 400}));     // Off screen
    CHECK(projectToScreen({0, 2.95f, -5}, viewProjection, {800, 400}, 50.0f)); // Within the margin
}

TEST_CASE("PropInspect: orbit, zoom and pages with clamped limits (#414)") {
    PropInspect inspect;
    const MeshCollider mesh = MeshCollider::fromMesh(primitives::box(glm::vec3(0.4f, 0.6f, 0.05f)));
    inspect.begin(&mesh, glm::vec3(0.0f), 3, 5.0f);
    CHECK(inspect.distance() == doctest::Approx(2.0f)); // Clamped to maxDistance
    inspect.rotate(100.0f, 1000.0f);
    CHECK(inspect.yawDegrees() == doctest::Approx(30.0f));
    CHECK(inspect.pitchDegrees() == doctest::Approx(80.0f));
    inspect.zoom(100.0f);
    CHECK(inspect.distance() == doctest::Approx(0.35f));
    inspect.previousPage();
    CHECK(inspect.page() == 2);
    inspect.nextPage();
    CHECK(inspect.page() == 0);
    inspect.end();
    CHECK_FALSE(inspect.active());
    CHECK_FALSE(inspect.pick(PropInspect::viewRay({0, 0}, 1.0f, 1.0f)));
}

TEST_CASE("PropInspect: rotated props hit their exact surface sub-hotspots (#414)") {
    // A letter: 0.4 × 0.6 card, front face at local z = +0.025. Stamp in the top-right corner of the front,
    // signature at the bottom of the back (page 1 = flipped over)
    const MeshCollider letter = MeshCollider::fromMesh(primitives::box(glm::vec3(0.4f, 0.6f, 0.05f)));
    PropInspect inspect;
    inspect.begin(&letter, glm::vec3(0.0f), 2, 1.0f);
    inspect.addSubHotspot({"stamp", Aabb({0.1f, 0.2f, 0.02f}, {0.2f, 0.3f, 0.03f}), -1});
    inspect.addSubHotspot({"signature", Aabb({-0.15f, -0.3f, -0.03f}, {0.15f, -0.2f, -0.02f}), 1});

    // Looking straight at the front: the ray through the stamp's projected centre hits it
    const float fov = glm::radians(40.0f);
    auto rayTo = [&](const glm::vec3& local) {
        const glm::vec3 view = glm::vec3(inspect.modelMatrix() * glm::vec4(local, 1.0f));
        return Ray(glm::vec3(0.0f), glm::normalize(view));
    };
    std::optional<InspectHit> hit = inspect.pick(rayTo({0.15f, 0.25f, 0.025f}));
    REQUIRE(hit);
    CHECK(hit->id == "stamp");
    CHECK(hit->localNormal.z == doctest::Approx(1.0f));

    // Turn the letter 35° and tilt it: the same local point is still the stamp, a nearby point is not
    inspect.setAngles(35.0f, -20.0f);
    hit = inspect.pick(rayTo({0.15f, 0.25f, 0.025f}));
    REQUIRE(hit);
    CHECK(hit->id == "stamp");
    CHECK(glm::length(hit->localPoint - glm::vec3(0.15f, 0.25f, 0.025f)) < 1e-3f);
    hit = inspect.pick(rayTo({-0.1f, 0.25f, 0.025f}));
    REQUIRE(hit);
    CHECK(hit->id.empty());

    // Flip it over (yaw 180°): the signature on the back counts only on page 1
    inspect.setAngles(180.0f, 0.0f);
    const glm::vec3 signature(0.0f, -0.25f, -0.025f);
    hit = inspect.pick(rayTo(signature));
    REQUIRE(hit);
    CHECK(hit->id.empty());
    inspect.setPage(1);
    hit = inspect.pick(rayTo(signature));
    REQUIRE(hit);
    CHECK(hit->id == "signature");

    // A ray that misses the prop
    CHECK_FALSE(inspect.pick(PropInspect::viewRay({0.95f, 0.95f}, fov, 1.0f)));
}
