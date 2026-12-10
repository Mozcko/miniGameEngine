// action3d (#225): stamina, i-frames, damage, enemy AI, bonfire and the corpse run – headless
#include <doctest/doctest.h>
#include <examples/action3d/Action3D.h>
#include <examples/action3d/Humanoid.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

using namespace action3d;

namespace {
    void run(Game& g, const Input& in, int steps) {
        for (int i = 0; i < steps; ++i) g.step(in);
    }
    int count(Game& g, EventKind kind) {
        int n = 0;
        for (const Event& e : g.events()) n += e.kind == kind;
        return n;
    }
    // Places an enemy right in front of the player, facing it
    void faceEnemy(Game& g, std::size_t i, float distance) {
        g.setPlayer({0.0f, 0.0f, 0.0f}, 0.0f); // Facing +z
        Enemy& e = g.enemy(i);
        e.position = {0.0f, 0.0f, distance};
        e.yaw = 3.14159265f;
        for (std::size_t j = 0; j < g.enemies().size(); ++j)
            if (j != i) g.enemy(j).position = {9.0f, 0.0f, 9.0f}; // Out of the way
    }
} // namespace

TEST_CASE("action3d: the arena has collision, a connected navmesh and paths around pillars") {
    Game g;
    const Arena& a = g.arena();
    CHECK(a.collider.triangleCount() > 50);
    CHECK(a.navmesh.triangleCount() > 1000);
    CHECK(a.navmesh.regionCount() == 1);
    const mge::NavPath path =
        a.navmesh.findPath({-5.0f, 0.0f, -6.0f}, {-5.0f, 0.0f, -2.0f}); // Around a pillar
    REQUIRE(path.found());
    CHECK(path.length() > 4.0f);
    // The player stands on the floor and can't walk through a wall
    run(g, {}, 30);
    CHECK(g.playerPosition().y == doctest::Approx(0.0f).epsilon(0.02));
    Input north;
    north.move = {0.0f, 1.0f};
    run(g, north, 60 * 4);
    CHECK(g.playerPosition().z < 11.0f);
}

TEST_CASE("action3d: stamina gates attacks and rolls and regenerates after a delay") {
    Game g;
    g.setPlayer({0, 0, 5}, 0.0f);
    Input light;
    light.light = true;
    g.step(light);
    CHECK(g.action() == PlayerAction::LightAttack);
    CHECK(g.stamina() == doctest::Approx(g.rules.maxStamina - g.rules.lightCost));
    run(g, {}, 40); // Attack over, still in the regen delay
    const float after = g.stamina();
    run(g, {}, 60);
    CHECK(g.stamina() > after);
    // Empty stamina: nothing starts
    g.setStamina(0.0f);
    run(g, {}, 1);
    g.setStamina(0.0f);
    g.events().clear();
    Input roll;
    roll.roll = true;
    g.step(roll);
    CHECK(g.action() == PlayerAction::Move);
    CHECK(count(g, EventKind::NotEnoughStamina) == 1);
    // Any stamina left allows the action (it goes to 0)
    g.setStamina(5.0f);
    Input heavy;
    heavy.heavy = true;
    g.step(heavy);
    CHECK(g.action() == PlayerAction::HeavyAttack);
    CHECK(g.stamina() == 0.0f);
}

TEST_CASE("action3d: rolls have i-frames; hits outside them hurt and stagger") {
    Game g;
    faceEnemy(g, 0, 1.2f);
    Enemy& e = g.enemy(0);
    // An enemy strike lands during the roll's i-frames: no damage
    Input roll;
    roll.roll = true;
    roll.move = {1.0f, 0.0f}; // Sideways, staying in reach
    g.step(roll);
    run(g, {}, 3);
    REQUIRE(g.invulnerable());
    e.state = EnemyState::Strike;
    e.timer = 0.0f;
    e.struck = false;
    g.setPlayer(g.playerPosition(), g.playerYaw());
    e.position = g.playerPosition() + glm::vec3(0, 0, 1.0f);
    g.step({});
    CHECK(g.health() == g.rules.maxHealth);
    // After the roll: the next strike hurts
    run(g, {}, 60);
    REQUIRE_FALSE(g.invulnerable());
    g.events().clear();
    e.position = g.playerPosition() + glm::vec3(0, 0, 1.0f);
    e.yaw = 3.14159265f;
    e.state = EnemyState::Strike;
    e.timer = 0.0f;
    e.struck = false;
    g.step({});
    CHECK(g.health() == doctest::Approx(g.rules.maxHealth - g.rules.enemyDamage));
    CHECK(g.action() == PlayerAction::Hit);
    CHECK(count(g, EventKind::PlayerHit) == 1);
}

TEST_CASE("action3d: attacks hit once per swing in the hit window; heavy hits stagger; kills give souls") {
    Game g;
    faceEnemy(g, 0, 1.5f);
    Enemy& e = g.enemy(0);
    e.state = EnemyState::Chase;
    e.health = 100.0f; // Survives a light + a heavy hit
    Input light;
    light.light = true;
    g.step(light);
    run(g, {}, 40);
    CHECK(e.health == doctest::Approx(100.0f - g.rules.lightDamage)); // Once, not every frame
    g.enemy(0).position = {0.0f, 0.0f, g.playerPosition().z + 1.5f};
    Input heavy;
    heavy.heavy = true;
    g.setStamina(100.0f);
    run(g, {}, 30);
    g.events().clear();
    g.step(heavy);
    run(g, {}, 45);
    CHECK(count(g, EventKind::EnemyStaggered) == 1);
    CHECK(e.health == doctest::Approx(100.0f - g.rules.lightDamage - g.rules.heavyDamage));
    // A last hit kills it: 50 souls
    e.health = 5.0f;
    run(g, {}, 30);
    g.enemy(0).position = {0.0f, 0.0f, g.playerPosition().z + 1.5f};
    g.events().clear();
    g.step(light);
    run(g, {}, 40);
    CHECK_FALSE(e.alive());
    CHECK(g.souls() == g.rules.soulsPerKill);
    // Out of reach / behind: no hit
    Game miss;
    faceEnemy(miss, 0, -1.5f); // Behind the player
    miss.step(light);
    run(miss, {}, 40);
    CHECK(miss.enemies()[0].health == miss.rules.enemyHealth);
}

TEST_CASE("action3d: skeletons patrol, notice the player, chase along the navmesh and attack in windows") {
    Game g;
    g.setPlayer({0.0f, 0.0f, 9.5f}, 3.14159265f); // Far away, behind the bonfire
    run(g, {}, 60 * 3);
    CHECK(g.enemies()[0].state == EnemyState::Patrol);
    const glm::vec3 start = g.enemies()[0].position;
    run(g, {}, 60 * 2);
    CHECK(glm::length(g.enemies()[0].position - start) > 0.5f); // Walking the route
    // In plain view, close: notice → chase → windup → strike
    Enemy& e = g.enemy(0);
    g.setPlayer({e.position.x, 0.0f, e.position.z + 4.0f}, 3.14159265f);
    e.yaw = 0.0f; // Facing the player
    g.events().clear();
    bool noticed = false, chased = false, windup = false, struck = false;
    for (int i = 0; i < 60 * 6 && !struck; ++i) {
        g.step({});
        noticed = noticed || count(g, EventKind::EnemyNoticed) > 0;
        chased = chased || e.state == EnemyState::Chase;
        windup = windup || e.state == EnemyState::Windup;
        struck = struck || g.health() < g.rules.maxHealth;
        g.events().clear();
    }
    CHECK(noticed);
    CHECK(chased);
    CHECK(windup);
    CHECK(struck);
}

TEST_CASE("action3d: the corpse run and the bonfire, saved and continued") {
    const auto path =
        std::filesystem::temp_directory_path() /
        ("action3d_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".sav");
    Game g;
    g.setSaveFile(path);
    // Kill one skeleton for 50 souls
    faceEnemy(g, 0, 1.5f);
    g.enemy(0).health = 10.0f;
    Input light;
    light.light = true;
    g.step(light);
    run(g, {}, 40);
    REQUIRE(g.souls() == 50);

    // Die: the souls drop where the player fell
    const glm::vec3 deathSpot = g.playerPosition();
    g.setHealth(1.0f);
    g.enemy(1).position = deathSpot + glm::vec3(0, 0, 1.0f);
    g.enemy(1).yaw = 3.14159265f;
    g.enemy(1).state = EnemyState::Strike;
    g.enemy(1).timer = 0.0f;
    g.enemy(1).struck = false;
    g.step({});
    REQUIRE(g.dead());
    CHECK(g.souls() == 0);
    CHECK(g.drop().active);
    CHECK(g.drop().amount == 50);
    CHECK(glm::length(g.drop().position - deathSpot) < 0.01f);

    // Respawn at the bonfire: skeletons are back, full health
    g.respawn();
    CHECK(g.health() == g.rules.maxHealth);
    CHECK(g.enemies()[0].alive());
    CHECK(g.nearBonfire() == false); // Start is in front of the bonfire
    // Rest at the bonfire: saves (souls 0, the drop still out there)
    g.setPlayer(g.arena().bonfire + glm::vec3(0, 0, -1.0f), 0.0f);
    Input rest;
    rest.interact = true;
    g.step(rest);
    CHECK(count(g, EventKind::Rested) == 1);
    REQUIRE(std::filesystem::exists(path));

    // Continue from the save, walk to the drop: souls recovered
    Game continued;
    continued.setSaveFile(path);
    std::string error;
    REQUIRE_MESSAGE(continued.loadFromFile(&error), error);
    CHECK(continued.drop().active);
    continued.setPlayer(continued.drop().position + glm::vec3(0.5f, 0, 0), 0.0f);
    continued.step({});
    CHECK(continued.souls() == 50);
    CHECK_FALSE(continued.drop().active);

    // Dying again before recovering loses the old drop
    Game twice;
    twice.setPlayer({0, 0, 0}, 0.0f);
    twice.enemy(0).health = 1.0f;
    faceEnemy(twice, 0, 1.5f);
    twice.step(light);
    run(twice, {}, 40);
    for (int death = 0; death < 2; ++death) {
        twice.setHealth(1.0f);
        twice.enemy(1).position = twice.playerPosition() + glm::vec3(0, 0, 1.0f);
        twice.enemy(1).yaw = 3.14159265f;
        twice.enemy(1).state = EnemyState::Strike;
        twice.enemy(1).timer = 0.0f;
        twice.enemy(1).struck = false;
        twice.step({});
        REQUIRE(twice.dead());
        if (death == 0) twice.respawn();
    }
    CHECK(count(twice, EventKind::SoulsLost) == 1);
    CHECK_FALSE(twice.drop().active); // The second death had no souls to drop
    std::filesystem::remove(path);
}

TEST_CASE("action3d: lock-on picks the closest enemy in front") {
    Game g;
    g.setPlayer({0, 0, 0}, 0.0f);
    g.enemy(0).position = {0.0f, 0.0f, 4.0f};  // In front
    g.enemy(1).position = {0.0f, 0.0f, -3.0f}; // Behind, closer
    CHECK(g.lockOnCandidate() == 0);
    g.enemy(0).state = EnemyState::Dead;
    CHECK(g.lockOnCandidate() == 1);
    CHECK(g.lockOnCandidate(2.0f) == -1);
}

TEST_CASE("Humanoid: a valid skinned model whose clip lengths match the rules") {
    const mge::GltfModel model = action3d::buildHumanoid({});
    REQUIRE(model.meshes.size() == 1);
    REQUIRE(model.skins.size() == 1);
    const mge::GltfPrimitive& prim = model.meshes[0].primitives[0];
    CHECK(prim.mesh.validate().empty());
    REQUIRE(prim.joints.size() == prim.mesh.positions.size());
    REQUIRE(prim.weights.size() == prim.mesh.positions.size());
    const mge::GltfSkin& skin = model.skins[0];
    CHECK(skin.joints.size() == skin.inverseBindMatrices.size());
    for (const auto& j : prim.joints) CHECK(j.x < skin.joints.size());
    for (int node : skin.joints) CHECK((node >= 0 && std::size_t(node) < model.nodes.size()));

    // The clips' last keys are the actions' durations (the view plays them with the rules' action time)
    REQUIRE(model.animations.size() == std::size_t(action3d::kClipCount));
    const auto length = [&](int clip) {
        float end = 0.0f;
        for (const mge::GltfAnimationChannel& c : model.animations[std::size_t(clip)].channels) {
            CHECK(c.times.size() == c.values.size());
            end = std::max(end, c.times.back());
        }
        return end;
    };
    const action3d::Rules rules;
    CHECK(length(action3d::kRoll) == doctest::Approx(rules.rollTime));
    CHECK(length(action3d::kLight) == doctest::Approx(rules.lightTime));
    CHECK(length(action3d::kHeavy) == doctest::Approx(rules.heavyTime));
    CHECK(length(action3d::kHit) == doctest::Approx(rules.hitStunTime));
    CHECK(model.animations[action3d::kRun].name == "Run");
}
