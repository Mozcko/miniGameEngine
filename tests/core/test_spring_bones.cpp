// Hair, tails and clothes on springs (#550)
#include <doctest/doctest.h>

#include <mge/core/anim/SpringBones.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

using namespace mge;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    Joint joint(const char* name, int parent, const glm::vec3& at, const glm::quat& turned) {
        Joint out;
        out.name = name;
        out.parent = parent;
        out.rest.position = at;
        out.rest.rotation = turned;
        return out;
    }
    // A head with a tail of four bones that hangs behind it. The axes point anywhere
    Skeleton tail(float unit = 1.0f) {
        const glm::quat odd = glm::angleAxis(1.2f, glm::normalize(glm::vec3(1, 2, 3)));
        const glm::quat none(1, 0, 0, 0), back = glm::inverse(odd);
        return Skeleton({
            joint("root", -1, {0, 0, 0}, none),
            joint("head", 0, glm::vec3(0, 1.6f, 0) * unit, odd),
            joint("Hair_1", 1, back * glm::vec3(0, 0.1f, -0.12f) * unit, none),
            joint("Hair_2", 2, back * glm::vec3(0, -0.1f, -0.02f) * unit, back),
            joint("Hair_3", 3, glm::vec3(0, -0.1f, 0) * unit, none),
            joint("Hair_4", 4, glm::vec3(0, -0.1f, 0) * unit, none),
        });
    }

    struct Rig {
        Skeleton skeleton = tail();
        SpringBones springs{};
        SpringState state{};
        Pose pose{};
        glm::mat4 place{1.0f};
        glm::quat head{1, 0, 0, 0}; // On top of the rest pose

        Rig() { springs.chains.push_back({"Hair_1"}); }
        void step(float dt = kDt) {
            skeleton.restPose(pose);
            pose.local[1].rotation = head * pose.local[1].rotation;
            applySprings(springs, skeleton, pose, place, dt, state);
        }
        void run(float seconds, float dt = kDt) {
            for (int i = 0; i < int(std::lround(seconds / dt)); ++i) step(dt);
        }
        // In the model
        glm::vec3 at(const char* name) const {
            std::vector<glm::mat4> now;
            computeGlobalMatrices(skeleton, pose, now);
            return glm::vec3(now[std::size_t(skeleton.find(name))][3]);
        }
        glm::vec3 inWorld(const char* name) const { return glm::vec3(place * glm::vec4(at(name), 1.0f)); }
        // Of a joint, from the rest pose, in degrees
        float turned(const char* name) const {
            const auto i = std::size_t(skeleton.find(name));
            const float w = glm::dot(pose.local[i].rotation, skeleton.joints()[i].rest.rotation);
            return glm::degrees(2.0f * std::acos(std::min(std::abs(w), 1.0f)));
        }
    };
    float away(const glm::vec3& a, const glm::vec3& b) {
        return glm::distance(a, b);
    }
} // namespace

TEST_CASE("springs: the rest pose stays as it is, with gravity (#550)") {
    Rig rig;
    rig.place = glm::translate(glm::mat4(1.0f), glm::vec3(3, 0, -7)) *
                glm::rotate(glm::mat4(1.0f), 2.0f, glm::vec3(0, 1, 0));
    rig.step();
    const glm::vec3 end = rig.at("Hair_4");
    CHECK(away(end, glm::vec3(0, 1.4f, -0.14f)) < 1e-4f);
    rig.run(5.0f);
    CHECK(away(rig.at("Hair_4"), end) < 1e-4f);
    for (const char* name : {"Hair_1", "Hair_2", "Hair_3", "Hair_4"}) CHECK(rig.turned(name) < 0.1f);
    CHECK(rig.turned("head") == doctest::Approx(0.0f)); // Not one of them
}

TEST_CASE("springs: they come late, swing and settle, always in the same way (#550)") {
    Rig rig, same;
    const auto walk = [](Rig& r, std::vector<glm::vec3>* path) {
        r.step();
        for (int i = 0; i < 30; ++i) {
            r.place[3].x += 0.05f; // 3 m/s, all of a sudden
            r.step();
            if (path) path->push_back(r.at("Hair_4"));
        }
        for (int i = 0; i < 240; ++i) {
            r.step();
            if (path) path->push_back(r.at("Hair_4"));
        }
    };
    std::vector<glm::vec3> path, again;
    walk(rig, &path);
    walk(same, &again);
    CHECK(path == again);

    const auto x = [](const glm::vec3& a, const glm::vec3& b) { return a.x < b.x; };
    CHECK(std::min_element(path.begin(), path.begin() + 30, x)->x < -0.05f); // Behind
    CHECK(std::max_element(path.begin() + 30, path.end(), x)->x > 0.02f);    // It goes on when it stops
    CHECK(away(path.back(), glm::vec3(0, 1.4f, -0.14f)) < 2e-3f);
    // Bones don't get longer
    rig.place[3].x += 0.3f;
    rig.step();
    CHECK(away(rig.at("Hair_3"), rig.at("Hair_4")) == doctest::Approx(0.1f).epsilon(1e-3));

    // Without time, as it is
    const glm::vec3 now = rig.at("Hair_4");
    rig.step(0.0f);
    CHECK(away(rig.at("Hair_4"), now) < 1e-5f);
    // From the animation again
    rig.springs.reset();
    rig.step();
    CHECK(away(rig.at("Hair_4"), glm::vec3(0, 1.4f, -0.14f)) < 1e-5f);
}

TEST_CASE("springs: gravity, wind and how much they give (#550)") {
    const auto tilted = [](float gravity, float stiffness) {
        Rig rig;
        rig.springs.chains[0].gravity = gravity;
        rig.springs.chains[0].stiffness = stiffness;
        rig.step();
        rig.head = glm::angleAxis(glm::radians(80.0f), glm::vec3(0, 0, 1)); // An ear to the shoulder
        rig.run(4.0f);
        return rig.at("Hair_4");
    };
    const glm::vec3 stiff = tilted(0.0f, 2.0f);
    CHECK(tilted(1.0f, 2.0f).y < stiff.y - 0.05f);
    CHECK(tilted(1.0f, 1.0f).y < tilted(1.0f, 2.0f).y - 0.01f);

    Rig rig;
    rig.springs.wind = {0, 0, -12};
    rig.step();
    rig.run(4.0f);
    CHECK(rig.at("Hair_4").z < -0.2f);
    // Half of it
    const float all = rig.turned("Hair_3");
    rig.springs.strength = 0.5f;
    rig.step();
    CHECK(rig.turned("Hair_3") == doctest::Approx(0.5f * all).epsilon(0.05));
    rig.springs.strength = 0.0f;
    rig.step();
    CHECK(rig.turned("Hair_3") == doctest::Approx(0.0f));

    // As far as they are allowed to
    rig.springs.strength = 1.0f;
    rig.springs.wind = {0, 0, 4000};
    rig.springs.chains[0].maxDegrees = 25.0f;
    for (int i = 0; i < 120; ++i) {
        rig.step();
        for (const char* name : {"Hair_1", "Hair_2", "Hair_3", "Hair_4"}) CHECK(rig.turned(name) < 25.2f);
    }
    CHECK(rig.turned("Hair_2") > 20.0f);

    // Running evenly without air is like standing
    Rig runner;
    runner.springs.chains[0].air = 0.0f;
    runner.step();
    for (int i = 0; i < 600; ++i) {
        runner.place[3].x += 0.1f;
        runner.step();
    }
    CHECK(away(runner.at("Hair_4"), glm::vec3(0, 1.4f, -0.14f)) < 2e-3f);
}

TEST_CASE("springs: they don't go through the body (#550)") {
    Rig rig;
    rig.springs.chains[0].radius = 0.02f;
    SpringCollider neck = SpringCollider::between(rig.skeleton, "root", "head", 0.1f);
    CHECK(away(neck.b, glm::vec3(0, 1.6f, 0)) < 1e-5f);
    rig.springs.colliders.push_back(neck);
    SpringCollider ball;
    ball.joint = "nobody";
    ball.radius = 50.0f;
    rig.springs.colliders.push_back(ball); // Of another model: nothing
    rig.springs.wind = {0, 0, 40};         // Into the neck
    rig.step();
    float nearest = 1.0f;
    for (int i = 0; i < 300; ++i) {
        rig.step();
        for (const char* name : {"Hair_3", "Hair_4"}) {
            const glm::vec3 p = rig.at(name);
            nearest = std::min(nearest, glm::length(glm::vec2(p.x, p.z)));
        }
    }
    CHECK(nearest > 0.12f - 2e-3f);
    CHECK(nearest < 0.14f); // It touches it
    // Without the neck it goes to the other side
    rig.springs.colliders.clear();
    rig.run(2.0f);
    CHECK(rig.at("Hair_4").z > 0.0f);

    // Of the whole model, wherever it is
    ball.joint.clear();
    ball.a = ball.b = {0, 1.4f, -0.2f};
    ball.radius = 0.1f;
    rig.springs.wind = {0, 0, 0};
    rig.springs.colliders.push_back(ball);
    rig.place = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 0, 0));
    rig.run(3.0f);
    CHECK(away(rig.at("Hair_4"), ball.a) > 0.118f);
}

TEST_CASE("springs: put somewhere else, they go along (#550)") {
    Rig rig;
    rig.springs.wind = {6, 0, 0};
    rig.step();
    rig.run(3.0f);
    const glm::vec3 before = rig.at("Hair_4");
    rig.place = glm::translate(glm::mat4(1.0f), glm::vec3(900, 5, 0)); // Also when the origin moves
    rig.step();
    CHECK(away(rig.at("Hair_4"), before) < 5e-3f);
    // Turned around at once
    rig.springs.wind = {0, 0, 0};
    rig.run(3.0f);
    rig.place = rig.place * glm::rotate(glm::mat4(1.0f), 3.0f, glm::vec3(0, 1, 0));
    rig.step();
    CHECK(away(rig.at("Hair_4"), glm::vec3(0, 1.4f, -0.14f)) < 5e-3f);
}

TEST_CASE("springs: the same at any frame rate and in any unit (#550)") {
    const auto after = [](float dt, float unit) {
        Rig rig;
        rig.skeleton = tail(1.0f / unit);
        rig.springs.chains[0].radius /= unit;
        const glm::mat4 scaled = glm::scale(glm::mat4(1.0f), glm::vec3(unit));
        rig.place = scaled;
        rig.step(dt);
        std::vector<glm::vec3> out;
        const int each = int(std::lround(0.1f / dt));
        for (int i = 1; i <= 10 * each; ++i) {
            const float x = 0.3f * std::sin(6.0f * float(i) * dt);
            rig.place = glm::translate(glm::mat4(1.0f), glm::vec3(x, 0, 0)) * scaled;
            rig.step(dt);
            if (i % each == 0) out.push_back(rig.inWorld("Hair_4") - glm::vec3(x, 0, 0));
        }
        return out;
    };
    const std::vector<glm::vec3> sixty = after(1.0f / 60.0f, 1.0f);
    for (const auto& other : {after(1.0f / 30.0f, 1.0f), after(1.0f / 120.0f, 1.0f)})
        for (std::size_t i = 0; i < sixty.size(); ++i) CHECK(away(sixty[i], other[i]) < 0.06f);
    const std::vector<glm::vec3> centimetres = after(1.0f / 60.0f, 0.01f);
    for (std::size_t i = 0; i < sixty.size(); ++i) CHECK(away(sixty[i], centimetres[i]) < 1e-3f);
}

TEST_CASE("springs: which joints, and models with other shapes (#550)") {
    const glm::quat none(1, 0, 0, 0);
    const Skeleton skeleton({
        joint("Head", -1, {0, 1.5f, 0}, none),
        joint("Bone_HAIR_L_1", 0, {0.1f, 0, 0}, none),
        joint("Bone_hair_L_2", 1, {0, -0.1f, 0}, none),
        joint("strand_a", 1, {0.05f, -0.1f, 0}, none), // Two after one
        joint("hair_R_1", 0, {-0.1f, 0, 0}, none),
        joint("hair_R_2", 4, {0, 0, 0}, none), // No length
    });
    SpringBones springs;
    SpringChain like;
    like.stiffness = 3.0f;
    CHECK(springs.addChains(skeleton, "Hair", like) == 2);
    CHECK(springs.chains[0].joint == "Bone_HAIR_L_1");
    CHECK(springs.chains[1].joint == "hair_R_1");
    CHECK(springs.chains[1].stiffness == 3.0f);
    CHECK(springs.addChains(skeleton, "skirt") == 0);

    SpringState state;
    Pose pose;
    const auto fine = [&] {
        return std::all_of(pose.local.begin(), pose.local.end(), [](const Transform& t) {
            return std::abs(glm::dot(t.rotation, t.rotation) - 1.0f) < 1e-3f;
        });
    };
    glm::mat4 place(1.0f);
    for (int i = 0; i < 100; ++i) {
        place[3].x = 0.3f * float(i % 2);
        skeleton.restPose(pose);
        applySprings(springs, skeleton, pose, place, kDt, state);
        REQUIRE(fine());
    }
    // A chain more, and one less, on the way
    springs.chains.push_back({"strand_a"});
    springs.chains.erase(springs.chains.begin());
    for (int i = 0; i < 3; ++i) {
        skeleton.restPose(pose);
        applySprings(springs, skeleton, pose, place, kDt, state);
        CHECK(pose.local[1].rotation == skeleton.joint(1).rest.rotation);
        REQUIRE(fine());
    }

    // Settings that make no sense, and frames that take seconds
    for (const float stiffness : {0.0f, 1.0e4f, -3.0f})
        for (const float dt : {0.0f, 1e-6f, 0.5f, 30.0f}) {
            Rig rig;
            rig.springs.chains[0].stiffness = stiffness;
            rig.springs.chains[0].damping = -1.0f;
            rig.springs.chains[0].maxDegrees = 500.0f;
            rig.springs.wind = {1e4f, 0, 0};
            rig.springs.colliders.push_back({"head", {0, 0, 0}, {0, 0, 0}, 0.5f});
            for (int i = 0; i < 50; ++i) {
                rig.place[3].x += 0.4f;
                rig.step(dt);
            }
            const glm::vec3 end = rig.at("Hair_4");
            CHECK(std::isfinite(end.x + end.y + end.z));
            CHECK(away(rig.at("Hair_3"), end) == doctest::Approx(0.1f).epsilon(1e-2));
        }

    // Nothing to move, or a pose of another skeleton
    SpringBones empty;
    skeleton.restPose(pose);
    applySprings(empty, skeleton, pose, place, kDt, state);
    pose.local.pop_back();
    applySprings(springs, skeleton, pose, place, kDt, state);
    CHECK(pose.local.size() == 5);
}

TEST_CASE("springs: those of the root move the models below (#550)") {
    Registry registry;
    const Entity root = registry.create(), model = registry.create(), mesh = registry.create();
    registry.add<Parent>(model).entity = root;
    registry.add<Parent>(mesh).entity = model;
    CHECK(findSprings(registry, mesh) == nullptr);
    registry.add<SpringBones>(root).strength = 0.7f;
    REQUIRE(findSprings(registry, mesh));
    CHECK(findSprings(registry, mesh)->strength == 0.7f);
    registry.add<SpringBones>(mesh).strength = 0.2f;
    CHECK(findSprings(registry, mesh)->strength == 0.2f);
    CHECK(findSprings(registry, kNullEntity) == nullptr);
}
