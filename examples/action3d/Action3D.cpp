#include "Action3D.h"

#include <mge/core/ai/Perception.h>
#include <mge/core/serial/SaveFile.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/procgen/MeshOps.h>
#include <mge/procgen/Primitives.h>

#include <algorithm>
#include <cmath>

namespace action3d {

    namespace {
        constexpr float kPi = 3.14159265f;
        constexpr float kRadius = 0.35f;
        constexpr float kHeight = 1.8f;

        float wrapAngle(float a) {
            while (a > kPi) a -= 2.0f * kPi;
            while (a < -kPi) a += 2.0f * kPi;
            return a;
        }
        float approachAngle(float from, float to, float maxStep) {
            const float d = wrapAngle(to - from);
            return from + std::clamp(d, -maxStep, maxStep);
        }
        float yawOf(const glm::vec3& v) {
            return std::atan2(v.x, v.z);
        }
        float flatDistance(const glm::vec3& a, const glm::vec3& b) {
            return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
        }
        // Target in front within reach and the cone
        bool inReach(const glm::vec3& from, float yaw, const glm::vec3& target, float reach,
                     float coneDegrees) {
            const glm::vec3 d = target - from;
            const float dist = glm::length(glm::vec2(d.x, d.z));
            if (dist > reach) return false;
            if (dist < 0.4f) return true;
            const float angle = std::abs(wrapAngle(yawOf(d) - yaw));
            return angle <= glm::radians(coneDegrees) * 0.5f;
        }
    } // namespace

    // --- Arena ---

    Arena Arena::dungeon() {
        Arena a;
        const glm::vec4 stone{0.42f, 0.40f, 0.38f, 1.0f}, wall{0.32f, 0.30f, 0.30f, 1.0f},
            pillar{0.5f, 0.47f, 0.43f, 1.0f};
        const float half = 11.0f;
        a.boxes.push_back(
            {{0.0f, -0.25f, 0.0f}, {2.0f * half + 1.0f, 0.5f, 2.0f * half + 1.0f}, stone}); // Floor
        a.boxes.push_back({{0.0f, 2.0f, -half - 0.5f}, {2.0f * half + 2.0f, 4.0f, 1.0f}, wall});
        a.boxes.push_back({{0.0f, 2.0f, half + 0.5f}, {2.0f * half + 2.0f, 4.0f, 1.0f}, wall});
        a.boxes.push_back({{-half - 0.5f, 2.0f, 0.0f}, {1.0f, 4.0f, 2.0f * half}, wall});
        a.boxes.push_back({{half + 0.5f, 2.0f, 0.0f}, {1.0f, 4.0f, 2.0f * half}, wall});
        for (const glm::vec2 p : {glm::vec2(-5, -4), glm::vec2(5, -4), glm::vec2(-5, 3), glm::vec2(5, 3)})
            a.boxes.push_back({{p.x, 2.0f, p.y}, {1.4f, 4.0f, 1.4f}, pillar});
        a.boxes.push_back({{0.0f, 0.15f, -8.5f}, {6.0f, 0.3f, 3.0f}, stone}); // Low dais (a step)
        a.bonfire = {0.0f, 0.0f, 8.0f};
        a.playerStart = {0.0f, 0.0f, 6.0f};
        a.enemies.push_back(
            {{-6.0f, 0.0f, -7.0f}, {{-8.0f, 0.0f, -8.0f}, {-8.0f, 0.0f, 0.0f}, {-2.0f, 0.0f, -2.0f}}});
        a.enemies.push_back(
            {{6.0f, 0.0f, -7.0f}, {{8.0f, 0.0f, -8.0f}, {8.0f, 0.0f, 0.0f}, {2.0f, 0.0f, -2.0f}}});

        for (const Box& b : a.boxes) {
            mge::MeshData box = mge::primitives::box(b.size, b.color);
            for (glm::vec3& p : box.positions) p += b.center;
            mge::appendMesh(a.mesh, box);
        }
        a.collider = mge::MeshCollider::fromMesh(a.mesh);

        // Navmesh: a 0.5 m grid over the floor, minus the pillars (with the agent radius as margin)
        std::vector<glm::vec3> positions;
        std::vector<std::uint32_t> indices;
        const float cell = 0.5f;
        const int n = int(2.0f * (half - 0.4f) / cell);
        const float start = -(half - 0.4f);
        auto blocked = [&](float x, float z) {
            for (std::size_t i = 5; i < 9; ++i) {
                const Box& p = a.boxes[i];
                if (std::abs(x - p.center.x) < p.size.x * 0.5f + 0.45f &&
                    std::abs(z - p.center.z) < p.size.z * 0.5f + 0.45f)
                    return true;
            }
            return false;
        };
        for (int iz = 0; iz < n; ++iz)
            for (int ix = 0; ix < n; ++ix) {
                const float x0 = start + float(ix) * cell, z0 = start + float(iz) * cell;
                if (blocked(x0 + cell * 0.5f, z0 + cell * 0.5f)) continue;
                const auto base = static_cast<std::uint32_t>(positions.size());
                positions.insert(
                    positions.end(),
                    {{x0, 0, z0}, {x0, 0, z0 + cell}, {x0 + cell, 0, z0 + cell}, {x0 + cell, 0, z0}});
                indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            }
        a.navmesh = mge::NavMesh::build(positions, indices);
        return a;
    }

    // --- Save ---

    mge::json::Value SaveState::toJson() const {
        mge::json::Value::Object o;
        o["souls"] = souls;
        o["rested"] = rested;
        mge::json::Value::Object d;
        d["active"] = drop.active;
        d["amount"] = drop.amount;
        d["position"] = mge::json::Value::Array{mge::json::Value(double(drop.position.x)),
                                                mge::json::Value(double(drop.position.y)),
                                                mge::json::Value(double(drop.position.z))};
        o["drop"] = std::move(d);
        return o;
    }

    bool SaveState::fromJson(const mge::json::Value& value, SaveState& out) {
        if (!value.isObject() || !value["souls"].isNumber()) return false;
        SaveState s;
        s.souls = value.integer("souls");
        s.rested = value.boolean("rested");
        const mge::json::Value& d = value["drop"];
        s.drop.active = d.boolean("active");
        s.drop.amount = d.integer("amount");
        const mge::json::Value& p = d["position"];
        if (p.size() == 3)
            s.drop.position = {float(p[0].asNumber()), float(p[1].asNumber()), float(p[2].asNumber())};
        out = s;
        return true;
    }

    // --- Game ---

    Game::Game() : m_arena(Arena::dungeon()) {
        m_position = m_arena.playerStart;
        m_health = rules.maxHealth;
        m_stamina = rules.maxStamina;
        spawnEnemies();
    }

    void Game::spawnEnemies() {
        m_enemies.clear();
        for (const Arena::Spawn& s : m_arena.enemies) {
            Enemy e;
            e.position = s.position;
            e.health = rules.enemyHealth;
            e.yaw = 0.0f;
            m_enemies.push_back(e);
        }
        m_hitThisSwing.assign(m_enemies.size(), false);
    }

    void Game::setPlayer(const glm::vec3& position, float yaw) {
        m_position = position;
        m_yaw = yaw;
    }

    bool Game::invulnerable() const {
        return m_action == PlayerAction::Roll && m_actionTime >= rules.rollIFrameStart &&
               m_actionTime < rules.rollIFrameEnd;
    }

    bool Game::nearBonfire() const {
        return flatDistance(m_position, m_arena.bonfire) < rules.bonfireRadius;
    }

    int Game::lockOnCandidate(float range) const {
        int best = -1;
        float bestScore = 1e9f;
        for (std::size_t i = 0; i < m_enemies.size(); ++i) {
            const Enemy& e = m_enemies[i];
            if (!e.alive()) continue;
            const float d = flatDistance(e.position, m_position);
            if (d > range) continue;
            const float angle = std::abs(wrapAngle(yawOf(e.position - m_position) - m_yaw));
            const float score = d + angle * 3.0f;
            if (score < bestScore) {
                bestScore = score;
                best = int(i);
            }
        }
        return best;
    }

    bool Game::spend(float cost) {
        if (m_stamina <= 0.0f) {
            m_events.push_back({EventKind::NotEnoughStamina, m_position});
            return false;
        }
        m_stamina = std::max(0.0f, m_stamina - cost); // Allowed while any stamina is left (goes to 0)
        m_staminaCooldown = rules.staminaDelay;
        return true;
    }

    void Game::moveCapsule(glm::vec3& feet, const glm::vec3& delta, float radius, bool& grounded) const {
        mge::Capsule capsule;
        capsule.feet = feet;
        capsule.radius = radius;
        capsule.height = kHeight;
        mge::CapsuleMoveOptions options;
        options.wasGrounded = grounded;
        options.stepHeight = 0.35f;
        const mge::CapsuleMoveResult r = mge::moveCapsule(capsule, delta, m_arena.collider, options);
        feet = r.feet;
        grounded = r.grounded;
    }

    void Game::hitPlayer(float damage, const glm::vec3& from) {
        if (invulnerable() || dead()) return;
        m_health = std::max(0.0f, m_health - damage);
        if (m_health <= 0.0f) {
            m_action = PlayerAction::Dead;
            m_actionTime = 0.0f;
            // The corpse run: souls drop here; an older drop is lost
            if (m_drop.active) m_events.push_back({EventKind::SoulsLost, m_drop.position, m_drop.amount});
            m_drop = {m_souls > 0, m_position, m_souls};
            m_souls = 0;
            m_events.push_back({EventKind::PlayerDied, m_position});
            return;
        }
        m_action = PlayerAction::Hit;
        m_actionTime = 0.0f;
        m_yaw = yawOf(from - m_position);
        m_events.push_back({EventKind::PlayerHit, m_position, int(damage)});
    }

    void Game::updatePlayer(const Input& input) {
        const float dt = kStep;
        m_actionTime += dt;
        m_staminaCooldown = std::max(0.0f, m_staminaCooldown - dt);
        const bool busy = m_action != PlayerAction::Move;

        // Start actions (only from free movement)
        if (!busy) {
            const glm::vec2 move = glm::length(input.move) > 1.0f ? glm::normalize(input.move) : input.move;
            if (input.roll && spend(rules.rollCost)) {
                m_action = PlayerAction::Roll;
                m_actionTime = 0.0f;
                m_rollDirection = glm::length(move) > 0.1f ? glm::normalize(move)
                                                           : glm::vec2(std::sin(m_yaw), std::cos(m_yaw));
                m_yaw = std::atan2(m_rollDirection.x, m_rollDirection.y);
                m_events.push_back({EventKind::Rolled, m_position});
            } else if ((input.light || input.heavy) &&
                       spend(input.heavy ? rules.heavyCost : rules.lightCost)) {
                m_action = input.heavy ? PlayerAction::HeavyAttack : PlayerAction::LightAttack;
                m_actionTime = 0.0f;
                std::fill(m_hitThisSwing.begin(), m_hitThisSwing.end(), false);
                m_events.push_back({EventKind::Attack, m_position, input.heavy ? 1 : 0});
            } else if (input.interact && nearBonfire()) {
                // Rest: full health, enemies back, checkpoint, save
                m_health = rules.maxHealth;
                m_stamina = rules.maxStamina;
                m_rested = true;
                spawnEnemies();
                if (!m_saveFile.empty()) mge::writeSaveFile(m_saveFile, saveState().toJson(), kSaveVersion);
                m_events.push_back({EventKind::Rested, m_arena.bonfire});
            }
        }

        // Regeneration after the action checks: an empty bar stays empty this step
        if (m_action == PlayerAction::Move && m_staminaCooldown <= 0.0f)
            m_stamina = std::min(rules.maxStamina, m_stamina + rules.staminaRegen * dt);

        glm::vec3 delta{0.0f, 0.0f, 0.0f};
        switch (m_action) {
        case PlayerAction::Move: {
            const glm::vec2 move = glm::length(input.move) > 1.0f ? glm::normalize(input.move) : input.move;
            if (glm::length(move) > 0.05f) {
                m_yaw = approachAngle(m_yaw, std::atan2(move.x, move.y), 12.0f * dt);
                delta = glm::vec3(move.x, 0.0f, move.y) * rules.runSpeed * dt;
            }
            break;
        }
        case PlayerAction::Roll:
            delta = glm::vec3(m_rollDirection.x, 0.0f, m_rollDirection.y) * rules.rollSpeed * dt *
                    (1.0f - m_actionTime / rules.rollTime * 0.5f);
            if (m_actionTime >= rules.rollTime) m_action = PlayerAction::Move;
            break;
        case PlayerAction::LightAttack:
        case PlayerAction::HeavyAttack: {
            const bool heavy = m_action == PlayerAction::HeavyAttack;
            const float start = heavy ? rules.heavyHitStart : rules.lightHitStart;
            const float end = heavy ? rules.heavyHitEnd : rules.lightHitEnd;
            // A small lunge during the hit window
            if (m_actionTime >= start && m_actionTime < end)
                delta = glm::vec3(std::sin(m_yaw), 0.0f, std::cos(m_yaw)) * (heavy ? 2.5f : 1.5f) * dt;
            if (m_actionTime >= start && m_actionTime < end) {
                for (std::size_t i = 0; i < m_enemies.size(); ++i) {
                    Enemy& e = m_enemies[i];
                    if (!e.alive() || m_hitThisSwing[i]) continue;
                    if (!inReach(m_position, m_yaw, e.position, rules.attackReach, rules.attackConeDegrees))
                        continue;
                    m_hitThisSwing[i] = true;
                    e.health -= heavy ? rules.heavyDamage : rules.lightDamage;
                    e.memory = 6.0f;
                    e.lastSeen = m_position;
                    m_events.push_back({EventKind::EnemyHit, e.position + glm::vec3(0, 1.2f, 0)});
                    if (e.health <= 0.0f) {
                        e.state = EnemyState::Dead;
                        e.timer = 0.0f;
                        m_souls += rules.soulsPerKill;
                        m_events.push_back({EventKind::EnemyKilled, e.position, rules.soulsPerKill});
                    } else if (heavy || e.state == EnemyState::Notice || e.state == EnemyState::Patrol) {
                        e.state = EnemyState::Stagger;
                        e.timer = 0.0f;
                        m_events.push_back({EventKind::EnemyStaggered, e.position});
                    } else if (e.state != EnemyState::Windup && e.state != EnemyState::Strike) {
                        e.state = EnemyState::Chase;
                    }
                }
            }
            if (m_actionTime >= (heavy ? rules.heavyTime : rules.lightTime)) m_action = PlayerAction::Move;
            break;
        }
        case PlayerAction::Hit:
            if (m_actionTime >= rules.hitStunTime) m_action = PlayerAction::Move;
            break;
        case PlayerAction::Dead: return;
        }
        // Gravity and collision
        m_verticalSpeed = m_grounded ? -1.0f : std::max(m_verticalSpeed - 25.0f * dt, -30.0f);
        delta.y = m_verticalSpeed * dt;
        moveCapsule(m_position, delta, kRadius, m_grounded);

        // Recovering the drop
        if (m_drop.active && flatDistance(m_position, m_drop.position) < rules.dropRadius) {
            m_souls += m_drop.amount;
            m_events.push_back({EventKind::SoulsRecovered, m_drop.position, m_drop.amount});
            m_drop = {};
        }
    }

    void Game::updateEnemy(Enemy& e) {
        const float dt = kStep;
        e.timer += dt;
        if (e.state == EnemyState::Dead) return;
        const glm::vec3 eye = e.position + glm::vec3(0, 1.6f, 0);
        mge::SightSettings sight;
        sight.range = 10.0f;
        sight.fovDegrees = 120.0f;
        sight.closeRange = 2.5f;
        const bool sees =
            !dead() && mge::inSightCone(eye, e.forward(), m_position + glm::vec3(0, 1.0f, 0), sight);
        if (sees) {
            e.lastSeen = m_position;
            e.memory = 4.0f;
        } else {
            e.memory = std::max(0.0f, e.memory - dt);
        }
        const float distance = flatDistance(e.position, m_position);
        auto moveTowards = [&](const glm::vec3& target, float speed) {
            e.repath -= dt;
            if (e.path.empty() || e.repath <= 0.0f) {
                const mge::NavPath path = m_arena.navmesh.findPath(e.position, target);
                e.path = path.points;
                if (!e.path.empty()) e.path.erase(e.path.begin());
                e.repath = 0.4f;
            }
            if (e.path.empty()) return;
            glm::vec3 to = e.path.front() - e.position;
            to.y = 0.0f;
            if (glm::length(to) < 0.2f) {
                e.path.erase(e.path.begin());
                return;
            }
            e.yaw = approachAngle(e.yaw, yawOf(to), 8.0f * dt);
            const glm::vec3 step = glm::normalize(to) * std::min(speed * dt, glm::length(to));
            bool grounded = true;
            moveCapsule(e.position, step + glm::vec3(0, -0.02f, 0), kRadius, grounded);
        };
        switch (e.state) {
        case EnemyState::Patrol: {
            const auto& route = m_arena.enemies[std::size_t(&e - m_enemies.data())].patrol;
            if (sees) {
                e.state = EnemyState::Notice;
                e.timer = 0.0f;
                e.path.clear();
                m_events.push_back({EventKind::EnemyNoticed, e.position + glm::vec3(0, 2.2f, 0)});
                break;
            }
            if (route.empty()) break;
            const glm::vec3 target = route[std::size_t(e.patrolIndex) % route.size()];
            if (flatDistance(e.position, target) < 0.5f) {
                e.patrolIndex = (e.patrolIndex + 1) % int(route.size());
                e.path.clear();
            }
            moveTowards(target, rules.enemySpeed * 0.5f);
            break;
        }
        case EnemyState::Notice:
            e.yaw = approachAngle(e.yaw, yawOf(m_position - e.position), 6.0f * dt);
            if (e.timer >= rules.enemyNoticeTime) {
                e.state = EnemyState::Chase;
                e.timer = 0.0f;
            }
            break;
        case EnemyState::Chase:
            if (e.memory <= 0.0f || dead()) {
                e.state = EnemyState::Patrol;
                e.path.clear();
                break;
            }
            if (distance < rules.enemyAttackRange && sees) {
                e.state = EnemyState::Windup;
                e.timer = 0.0f;
                e.struck = false;
                break;
            }
            moveTowards(e.lastSeen, rules.enemySpeed);
            break;
        case EnemyState::Windup:
            e.yaw = approachAngle(e.yaw, yawOf(m_position - e.position), 4.0f * dt);
            if (e.timer >= rules.enemyWindup) {
                e.state = EnemyState::Strike;
                e.timer = 0.0f;
            }
            break;
        case EnemyState::Strike:
            if (!e.struck && inReach(e.position, e.yaw, m_position, rules.enemyAttackRange + 0.3f, 100.0f)) {
                e.struck = true;
                hitPlayer(rules.enemyDamage, e.position);
            }
            if (e.timer >= rules.enemyActive) {
                e.state = EnemyState::Recover;
                e.timer = 0.0f;
            }
            break;
        case EnemyState::Recover:
            if (e.timer >= rules.enemyRecover) {
                e.state = EnemyState::Chase;
                e.timer = 0.0f;
            }
            break;
        case EnemyState::Stagger:
            if (e.timer >= rules.enemyStagger) {
                e.state = EnemyState::Chase;
                e.timer = 0.0f;
                e.memory = std::max(e.memory, 3.0f);
            }
            break;
        case EnemyState::Dead: break;
        }
    }

    void Game::step(const Input& input) {
        updatePlayer(input);
        for (Enemy& e : m_enemies) updateEnemy(e);
    }

    void Game::respawn() {
        m_position = m_arena.playerStart;
        m_yaw = kPi;
        m_health = rules.maxHealth;
        m_stamina = rules.maxStamina;
        m_action = PlayerAction::Move;
        m_actionTime = 0.0f;
        spawnEnemies();
        m_events.push_back({EventKind::Respawned, m_position});
    }

    SaveState Game::saveState() const {
        return {m_souls, m_drop, m_rested};
    }

    bool Game::loadFromFile(std::string* error) {
        const mge::SaveReadResult read = mge::readSaveFile(m_saveFile, kSaveVersion);
        SaveState s;
        if (!read || !SaveState::fromJson(*read.data, s)) {
            if (error) *error = read ? "not an action3d save" : read.error;
            return false;
        }
        m_souls = s.souls;
        m_drop = s.drop;
        m_rested = s.rested;
        respawn();
        m_events.clear();
        return true;
    }

} // namespace action3d
