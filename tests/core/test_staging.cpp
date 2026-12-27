#include <doctest/doctest.h>

#include <mge/core/anim/Attention.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/ecs/Registry.h>

#include <algorithm>
#include <cmath>
#include <memory>

using namespace mge;

namespace {
    AnimationClip moving(const char* name, float duration, glm::vec3 from, glm::vec3 to) {
        AnimationClip clip;
        clip.name = name;
        AnimationChannel channel;
        channel.joint = 0;
        channel.times = {0.0f, duration};
        channel.values = {glm::vec4(from, 0), glm::vec4(to, 0)};
        clip.channels.push_back(channel);
        clip.computeDuration();
        return clip;
    }

    // The hips are the root. "walk" goes 1.5 m in each second; "sit_down" 0.4 m back and down
    struct Body {
        Skeleton skeleton;
        std::vector<AnimationClip> clips;
        std::shared_ptr<StageMoves> moves = std::make_shared<StageMoves>();

        Body() {
            Joint hips;
            hips.name = "hips";
            hips.rest.position = {0, 1, 0};
            skeleton = Skeleton({hips});
            clips = {moving("walk", 1.0f, {0, 1, 0}, {0, 1, 1.5f}),
                     moving("sit_down", 1.2f, {0, 1, 0}, {0, 0.5f, -0.4f}),
                     moving("sitting", 2.0f, {0, 0.5f, 0}, {0, 0.5f, 0}),
                     moving("idle", 2.0f, {0, 1, 0}, {0, 1, 0})};
            moves->gaits["walk"] = {"walk"};
            moves->poses["sit"] = {"sit_down", "sitting", ""};
            moves->useClips(clips, skeleton);
        }
    };

    struct Scene {
        Body body;
        Registry registry;
        StageSet stage;
        Entity ana = registry.create();

        Scene() {
            registry.add<Transform>(ana);
            registry.add<Staging>(ana).moves = body.moves;
            stage.marks["door"] = {{4, 0, 3}, facing(-90)};
            stage.marks["bench"] = {{-3, 0, 2}, facing(180), "sit"};
        }
        const Transform& at() { return registry.get<Transform>(ana); }
        Staging& staging() { return registry.get<Staging>(ana); }
        float yaw() { return yawOf(at().rotation); }
        // Until it's there; how long it took
        float go(float dt = 1.0f / 60.0f) {
            float time = 0.0f;
            updateStaging(registry, dt);
            while (staging().busy() && time < 60.0f) {
                updateStaging(registry, dt);
                time += dt;
            }
            return time;
        }
        Pose pose() {
            Pose out = body.skeleton.restPose();
            applyOverlay(registry.get<AnimationOverlay>(ana), body.skeleton, body.clips, out);
            return out;
        }
    };

    float angleBetween(float a, float b) {
        return std::abs(std::remainder(a - b, 360.0f));
    }

    float flat(const glm::vec3& v) {
        return glm::length(glm::vec2(v.x, v.z));
    }

    // A room of 10 x 10, with a wall between z = -0.5 and 0.5 that leaves a door from x = 3 to 5
    std::shared_ptr<NavMesh> room() {
        const std::vector<glm::vec3> v = {{-5, 0, -5},    {5, 0, -5},   {5, 0, -0.5f}, {3, 0, -0.5f},
                                          {-5, 0, -0.5f}, {5, 0, 0.5f}, {3, 0, 0.5f},  {-5, 0, 0.5f},
                                          {-5, 0, 5},     {5, 0, 5}};
        const std::vector<std::uint32_t> i = {0, 4, 3, 0, 3, 1, 1, 3, 2, 3, 6, 2,
                                              2, 6, 5, 7, 8, 6, 6, 8, 9, 6, 9, 5};
        return std::make_shared<NavMesh>(NavMesh::build(v, i));
    }
} // namespace

TEST_CASE("staging: an actor arrives at its mark and looks where it says") {
    for (const float dt : {1.0f / 60.0f, 1.0f / 24.0f, 0.4f}) {
        Scene scene;
        REQUIRE(stageWalk(scene.registry, scene.ana, scene.stage, "MARK_door"));
        CHECK(scene.staging().busy());
        const float seconds = scene.go(dt);
        CHECK(glm::distance(scene.at().position, glm::vec3(4, 0, 3)) < 1e-4f);
        CHECK(angleBetween(scene.yaw(), -90) < 0.01f);
        CHECK(seconds > 5.0f / 1.5f); // 5 metres
        CHECK(seconds < 5.0f / 1.5f + 2.0f);
    }
    Scene scene;
    CHECK_FALSE(stageWalk(scene.registry, scene.ana, scene.stage, "window"));
    CHECK_FALSE(stageWalk(scene.registry, Entity{}, scene.stage, "door"));
    CHECK_FALSE(scene.staging().busy());
}

TEST_CASE("staging: its feet don't slide: it goes as far as the clip") {
    Scene scene;
    stageWalk(scene.registry, scene.ana, scene.stage, glm::vec3(0, 0, 6));
    glm::vec3 before = scene.at().position;
    float clipBefore = 0.0f;
    int compared = 0;
    updateStaging(scene.registry, 0.0f);
    while (scene.staging().busy()) {
        updateStaging(scene.registry, 1.0f / 60.0f);
        const auto& clips = scene.registry.get<AnimationOverlay>(scene.ana).clips;
        const auto walk =
            std::find_if(clips.begin(), clips.end(), [](const ClipPlay& c) { return c.clip == "walk"; });
        const float moved = glm::distance(scene.at().position, before);
        CHECK(moved < 1.5f / 60.0f + 1e-4f); // Never faster than it can
        before = scene.at().position;
        if (walk == clips.end()) continue;
        if (walk->weight > 0.99f) {
            CHECK(moved == doctest::Approx((walk->time - clipBefore) * 1.5f).epsilon(0.02));
            ++compared;
        }
        clipBefore = walk->time;
        // And the clip doesn't move it a second time
        CHECK(flat(scene.pose().local[0].position) < 1e-5f);
    }
    CHECK(compared > 200);
}

TEST_CASE("staging: it goes around the walls") {
    Scene scene;
    scene.stage.floor = room();
    scene.registry.get<Transform>(scene.ana).position = {-4, 0, -4};
    REQUIRE(stageWalk(scene.registry, scene.ana, scene.stage, glm::vec3(-4, 0, 4), 45.0f));
    updateStaging(scene.registry, 0.0f);
    float turned = 0.0f, yaw = scene.yaw();
    while (scene.staging().busy()) {
        updateStaging(scene.registry, 1.0f / 60.0f);
        const glm::vec3 p = scene.at().position;
        if (std::abs(p.z) < 0.49f) CHECK(p.x > 2.99f);
        turned = std::max(turned, angleBetween(scene.yaw(), yaw)); // Never at once
        yaw = scene.yaw();
    }
    CHECK(turned < 12.0f);
    CHECK(glm::distance(scene.at().position, glm::vec3(-4, 0, 4)) < 1e-4f);
    CHECK(angleBetween(scene.yaw(), 45) < 0.01f);

    CHECK_FALSE(stageWalk(scene.registry, scene.ana, scene.stage, glm::vec3(40, 0, 4))); // Outside
}

TEST_CASE("staging: a floor that goes up") {
    StageSet stage;
    // Flat, a ramp of 1 m, and flat
    const std::vector<glm::vec3> v = {{-1, 0, 0}, {1, 0, 0}, {-1, 0, 2}, {1, 0, 2},
                                      {-1, 1, 4}, {1, 1, 4}, {-1, 1, 6}, {1, 1, 6}};
    std::vector<std::uint32_t> i;
    for (std::uint32_t k = 0; k < 6; k += 2)
        for (const std::uint32_t n : {k, k + 2, k + 1, k + 1, k + 2, k + 3}) i.push_back(n);
    stage.floor = std::make_shared<NavMesh>(NavMesh::build(v, i));
    const std::vector<glm::vec3> way = stage.way({0, 0, 0.5f}, {0, 1, 5.5f});
    REQUIRE(way.size() > 2);
    for (const glm::vec3& p : way)
        CHECK(p.y == doctest::Approx(std::clamp((p.z - 2.0f) / 2.0f, 0.0f, 1.0f)).epsilon(0.02));
}

TEST_CASE("staging: it sits down exactly on its seat, and stands up again") {
    Scene scene;
    REQUIRE(stageWalk(scene.registry, scene.ana, scene.stage, "bench"));
    CHECK(scene.staging().pose() == "sit");
    // First to where one sits down from, which the clip says: 0.4 m in front of it
    updateStaging(scene.registry, 0.0f);
    float nearest = 100.0f;
    while (scene.staging().busy()) {
        updateStaging(scene.registry, 1.0f / 60.0f);
        nearest = std::min(nearest, glm::distance(scene.at().position, glm::vec3(-3, 0, 1.6f)));
    }
    CHECK(nearest < 0.01f);
    CHECK(glm::distance(scene.at().position, glm::vec3(-3, 0, 2)) < 1e-4f);
    CHECK(angleBetween(scene.yaw(), 180) < 0.01f);
    CHECK(scene.pose().local[0].position.y == doctest::Approx(0.5f));
    CHECK(flat(scene.pose().local[0].position) < 1e-5f);

    // It stays, also if the game moves it with the bench
    scene.registry.get<Transform>(scene.ana).position.x = -2.0f;
    for (int i = 0; i < 60; ++i) updateStaging(scene.registry, 1.0f / 60.0f);
    CHECK(scene.at().position.x == -2.0f);
    CHECK(scene.pose().local[0].position.y == doctest::Approx(0.5f));

    // Without a clip to stand up: the other one, backwards
    REQUIRE(stageStand(scene.registry, scene.ana));
    CHECK(scene.go() == doctest::Approx(1.2f).epsilon(0.05));
    CHECK(glm::distance(scene.at().position, glm::vec3(-2, 0, 1.6f)) < 1e-4f);
    CHECK(scene.staging().pose().empty());
    for (int i = 0; i < 30; ++i) updateStaging(scene.registry, 1.0f / 60.0f);
    CHECK(scene.pose().local[0].position.y == doctest::Approx(1.0f));

    // From the bench to the door it stands up by itself
    stagePlace(scene.registry, scene.ana, scene.stage, "bench");
    updateStaging(scene.registry, 1.0f / 60.0f);
    CHECK(scene.at().position == glm::vec3(-3, 0, 2));
    CHECK(scene.pose().local[0].position.y == doctest::Approx(0.5f));
    stageWalk(scene.registry, scene.ana, scene.stage, "door");
    scene.go();
    CHECK(glm::distance(scene.at().position, glm::vec3(4, 0, 3)) < 1e-4f);
}

TEST_CASE("staging: it can change its mind without jumping") {
    Scene scene;
    stageWalk(scene.registry, scene.ana, scene.stage, "bench");
    const char* const orders[] = {"door", "bench", "door", "bench", "bench"};
    updateStaging(scene.registry, 0.0f);
    glm::vec3 before = scene.at().position;
    float yaw = scene.yaw(), height = 1.0f;
    int frame = 0;
    for (const char* mark : orders) {
        for (int i = 0; i < 97 || scene.staging().busy(); ++i, ++frame) {
            if (i == 97 && mark != orders[4]) break;
            updateStaging(scene.registry, 1.0f / 60.0f);
            CHECK(glm::distance(scene.at().position, before) < 0.04f);
            CHECK(angleBetween(scene.yaw(), yaw) < 12.0f);
            const float now = scene.pose().local[0].position.y;
            CHECK(std::abs(now - height) < 0.06f);
            before = scene.at().position;
            yaw = scene.yaw();
            height = now;
        }
        stageWalk(scene.registry, scene.ana, scene.stage, mark);
    }
    scene.go();
    CHECK(glm::distance(scene.at().position, glm::vec3(-3, 0, 2)) < 1e-4f);
}

TEST_CASE("staging: in the time that one says, and up to somebody") {
    Scene scene;
    Staging::Walk how;
    how.seconds = 2.0f;
    stageWalk(scene.registry, scene.ana, scene.stage, "door", how);
    CHECK(scene.staging().secondsLeft() == doctest::Approx(2.0f));
    CHECK(scene.go() == doctest::Approx(2.0f).epsilon(0.02));
    CHECK(glm::distance(scene.at().position, glm::vec3(4, 0, 3)) < 1e-4f);

    how.seconds = 0.0f;
    how.shortOf = 1.0f;
    stageWalk(scene.registry, scene.ana, scene.stage, glm::vec3(4, 0, -5), std::nullopt, how);
    scene.go();
    CHECK(glm::distance(scene.at().position, glm::vec3(4, 0, -4)) < 1e-4f);
    CHECK(angleBetween(scene.yaw(), 180) < 0.01f);

    stageTurn(scene.registry, scene.ana, glm::vec3(10, 0, -4));
    scene.go();
    CHECK(angleBetween(scene.yaw(), 90) < 0.01f);
    CHECK(glm::distance(scene.at().position, glm::vec3(4, 0, -4)) < 1e-4f);
}

TEST_CASE("staging: what it does depends only on the time") {
    Scene a, b;
    stageWalk(a.registry, a.ana, a.stage, "bench");
    stageWalk(b.registry, b.ana, b.stage, "bench");
    updateStaging(a.registry, 0.0f);
    float time = 0.0f;
    for (int i = 0; i < 40; ++i) {
        const float dt = i % 3 ? 0.05f : 0.21f;
        time += dt;
        updateStaging(a.registry, dt);
        b.staging().hold(time);
        const Transform there = b.staging().transformAt({});
        CHECK(glm::distance(there.position, a.at().position) < 1e-3f);
    }
    // Held: nobody else moves it
    updateStaging(b.registry, 1.0f);
    CHECK(b.staging().sinceOrder() == time);
    CHECK(b.at().position == glm::vec3(0));
}

TEST_CASE("staging: a pose without clips to get there, and no gait") {
    Registry registry;
    StageSet stage;
    stage.marks["wall"] = {{0, 0, 0}, facing(0), "lean"};
    const Entity ben = registry.create();
    registry.add<Transform>(ben).position = {0, 0, 5};
    CHECK_FALSE(stageWalk(registry, ben, stage, "wall")); // It has no Staging
    Staging& staging = registry.add<Staging>(ben);
    CHECK_FALSE(stageWalk(registry, ben, stage, "wall")); // Nor moves
    auto moves = std::make_shared<StageMoves>();
    moves->poses["lean"].loop = "leaning";
    staging.moves = moves;
    REQUIRE(stageWalk(registry, ben, stage, "wall"));
    for (int i = 0; i < 600; ++i) updateStaging(registry, 1.0f / 60.0f);
    CHECK_FALSE(registry.get<Staging>(ben).busy());
    CHECK(glm::length(registry.get<Transform>(ben).position) < 1e-4f);
    const auto& clips = registry.get<AnimationOverlay>(ben).clips;
    REQUIRE(clips.size() == 1);
    CHECK(clips[0].clip == "leaning");
    CHECK(clips[0].weight == 1.0f);
    registry.get<Staging>(ben).stop();
    updateStaging(registry, 0.1f);
    CHECK(registry.get<AnimationOverlay>(ben).clips.empty());
}

TEST_CASE("staging: the eyes of those who sit are lower") {
    Scene s;
    Joint hips, head;
    hips.name = "hips";
    hips.rest.position = {0, 1, 0};
    head.name = "Bip_Head";
    head.parent = 0;
    head.rest.position = {0, 0.6f, 0.1f};
    const Skeleton skeleton({hips, head});
    s.body.moves->useClips(s.body.clips, skeleton);
    CHECK(glm::distance(s.body.moves->poses["sit"].head, glm::vec3(0, -0.5f, 0)) < 1e-5f);

    s.registry.add<Attention>(s.ana, Attention::forSkeleton(skeleton));
    CHECK(glm::distance(eyesOf(s.registry, s.ana), glm::vec3(0, 1.6f, 0.1f)) < 1e-5f);
    REQUIRE(stageWalk(s.registry, s.ana, s.stage, "bench"));
    float lowest = 2.0f, before = 1.6f;
    for (int i = 0; i < 600; ++i) {
        updateStaging(s.registry, 1.0f / 60.0f);
        const float now = eyesOf(s.registry, s.ana).y;
        CHECK(now <= before + 1e-5f);
        CHECK(before - now < 0.05f);
        lowest = std::min(lowest, before = now);
    }
    CHECK(lowest == doctest::Approx(1.1f));

    // And who looks at her looks lower
    const Entity ben = s.registry.create();
    s.registry.add<Transform>(ben).position = {-3, 0, -1};
    s.registry.add<Attention>(ben); // Eyes at 1.6
    AttentionTarget target;
    target.entity = s.ana;
    CHECK(gazeAt(s.registry, ben, target).degrees.y < -5.0f);
    CHECK(gazeAt(s.registry, s.ana, {"", ben, {}, 0.0f, 1.0f}).degrees.y > 5.0f);

    stageStand(s.registry, s.ana);
    s.staging().finish();
    updateStaging(s.registry, 0.0f);
    CHECK(eyesOf(s.registry, s.ana).y == doctest::Approx(1.6f));
}
