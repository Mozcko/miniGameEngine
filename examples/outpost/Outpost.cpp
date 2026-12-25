#include <examples/outpost/Outpost.h>

#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace outpost {

    using mge::Entity;
    using mge::Transform;

    namespace {
        constexpr glm::vec2 kBaseAt(8.5f, 55.5f);
        constexpr glm::vec2 kTowersAt[] = {{30.5f, 32.5f}, {52.5f, 44.5f}, {50.5f, 10.5f}};
        constexpr float kTrainSeconds = 5.0f;
        constexpr float kRaidSeconds = 30.0f;

        glm::vec2 ground(const Transform& transform) {
            return {transform.position.x, transform.position.z};
        }
    } // namespace

    Game::Game(std::uint32_t seed) : m_fog({kSize, kSize}), m_random(seed) {
        // Rocks: a wall around the map, and heaps of them, but not where somebody lives
        std::vector<float> costs(static_cast<std::size_t>(kSize * kSize), 1.0f);
        const auto rock = [&](glm::ivec2 cell) {
            float& cost = costs[static_cast<std::size_t>(cell.y * kSize + cell.x)];
            if (cost > 0.0f) {
                cost = 0.0f;
                m_rocks.push_back(cell);
                m_fog.setHeight(cell, mge::FogOfWar::kWall);
            }
        };
        for (int i = 0; i < kSize; ++i) {
            for (const glm::ivec2 cell : {glm::ivec2(i, 0), {i, kSize - 1}, {0, i}, {kSize - 1, i}}) {
                rock(cell);
            }
        }
        for (int heap = 0; heap < 46; ++heap) {
            // One by one: compilers differ in the order in which they work out arguments
            const float across = m_random.nextFloat01();
            glm::vec2 at = 2.0f + glm::vec2(across, m_random.nextFloat01()) * (kSize - 4.0f);
            const float turn = m_random.nextFloat01() * 6.2831853f;
            for (int i = 0; i < 9; ++i) {
                bool room = glm::distance(at, kBaseAt) > 9.0f;
                for (const glm::vec2 tower : kTowersAt) {
                    room &= glm::distance(at, tower) > 5.0f;
                }
                if (room) {
                    rock(glm::clamp(glm::ivec2(glm::floor(at)), 1, kSize - 2));
                }
                const float bend = turn + (m_random.nextFloat01() - 0.5f) * 2.5f;
                at += glm::vec2(std::cos(bend), std::sin(bend));
            }
        }

        // What isn't a rock but is stood on by a building
        m_base = add(Kind::Base, kPlayer, kBaseAt);
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                const glm::ivec2 cell = glm::ivec2(kBaseAt) + glm::ivec2(x, y);
                costs[static_cast<std::size_t>(cell.y * kSize + cell.x)] = 0.0f;
            }
        }
        for (const glm::vec2 at : kTowersAt) {
            m_towers.push_back(add(Kind::Tower, kEnemy, at));
            const glm::ivec2 cell(at);
            costs[static_cast<std::size_t>(cell.y * kSize + cell.x)] = 0.0f;
        }
        m_orders.setMap({kSize, kSize}, std::move(costs));
        train(kPlayer, kBaseAt, 8);
        for (const glm::vec2 at : kTowersAt) {
            train(kEnemy, at, 3);
        }

        // Shots come last: they need to know who sees whom
        mge::addGroupOrderSystem(m_world, m_orders);
        mge::addFogSystem(m_world, m_fog);
        m_world.run(mge::SystemPhase::Fixed, 1.0f / 60.0f);
    }

    Entity Game::add(Kind kind, int team, glm::vec2 at) {
        const Entity entity = registry().create();
        registry().add<Transform>(entity).position = {at.x, 0.0f, at.y};
        auto& fighter = registry().add<Fighter>(entity);
        auto& selectable = registry().add<mge::Selectable>(entity);
        auto& viewer = registry().add<mge::FogViewer>(entity);
        fighter.kind = kind;
        fighter.yaw = m_random.nextFloat01() * 6.2831853f;
        selectable.team = viewer.team = team;
        selectable.kind = static_cast<int>(kind);
        viewer.radius = 9.0f;
        if (kind == Kind::Soldier) {
            selectable.priority = 1; // A box takes them, not the base
            auto& agent = registry().add<mge::NavAgent>(entity);
            agent.maxSpeed = 3.5f;
            agent.radius = 0.35f;
        } else {
            const bool tower = kind == Kind::Tower;
            fighter.health = fighter.most = tower ? 60.0f : 150.0f;
            fighter.range = tower ? 8.0f : 0.0f;
            fighter.damage = 2.0f;
            selectable.radius = tower ? 0.8f : 1.6f;
            viewer.eyeHeight = tower ? 3.0f : 0.0f;
        }
        return entity;
    }

    void Game::train(int team, glm::vec2 around, int count) {
        std::vector<Entity> fresh;
        for (int i = 0; i < count; ++i) {
            const float turn = m_random.nextFloat01() * 6.2831853f;
            fresh.push_back(
                add(Kind::Soldier, team, around + 2.4f * glm::vec2(std::cos(turn), std::sin(turn))));
        }
        const glm::vec2 out =
            around + glm::vec2(team == kPlayer ? 3.5f : -2.5f, team == kPlayer ? -3.5f : 1.0f);
        m_orders.move(registry(), fresh, {out.x, 0.0f, out.y});
    }

    std::vector<Entity> Game::soldiers(int team) {
        std::vector<Entity> all;
        registry().each<Fighter, mge::Selectable>(
            [&](Entity entity, const Fighter& fighter, const mge::Selectable& selectable) {
                if (fighter.kind == Kind::Soldier && selectable.team == team) {
                    all.push_back(entity);
                }
            });
        return all;
    }

    bool Game::seen(Entity entity) {
        if (registry().get<mge::Selectable>(entity).team == kPlayer) {
            return true;
        }
        const glm::ivec2 cell(ground(registry().get<Transform>(entity)));
        const bool stays = registry().get<Fighter>(entity).kind != Kind::Soldier;
        return m_fog.state(cell, kPlayer) >= (stays ? mge::FogState::Explored : mge::FogState::Visible);
    }

    std::vector<Shot> Game::takeShots() {
        return std::exchange(m_shots, {});
    }

    Entity Game::closestEnemy(Entity entity) {
        const glm::vec2 from = ground(registry().get<Transform>(entity));
        const int team = registry().get<mge::Selectable>(entity).team;
        Entity best;
        float bestDistance = registry().get<Fighter>(entity).range;
        registry().each<Fighter, mge::Selectable, Transform>(
            [&](Entity other, const Fighter&, const mge::Selectable& selectable, const Transform& at) {
                const glm::vec2 to = ground(at);
                const float distance = glm::distance(from, to) - selectable.radius;
                if (selectable.team != team && distance <= bestDistance &&
                    m_fog.visible(glm::ivec2(to), team)) {
                    best = other;
                    bestDistance = distance;
                }
            });
        return best;
    }

    void Game::fight(float dt) {
        std::vector<Entity> dead;
        registry().each<Fighter, Transform>([&](Entity entity, Fighter& fighter, Transform& at) {
            fighter.wait -= dt;
            const bool ready = fighter.range > 0.0f && fighter.wait <= 0.0f;
            if (ready) {
                fighter.target = closestEnemy(entity);
                fighter.wait = 0.1f; // Looks around again soon
            }
            Fighter* const victim = registry().tryGet<Fighter>(fighter.target);
            if (auto* orders = registry().tryGet<mge::UnitOrders>(entity)) {
                orders->hold = victim != nullptr; // Stands to shoot
            }
            glm::vec2 way(0.0f);
            if (victim) {
                const glm::vec3 to = registry().get<Transform>(fighter.target).position;
                way = glm::vec2(to.x, to.z) - ground(at);
                if (ready && victim->health > 0.0f) {
                    victim->health -= fighter.damage;
                    fighter.wait = fighter.reload * (0.9f + 0.2f * m_random.nextFloat01());
                    const bool kills = victim->health <= 0.0f;
                    const float high = fighter.kind == Kind::Tower ? 3.2f : 0.9f;
                    const float aim = victim->kind == Kind::Soldier ? 0.8f : 1.5f;
                    const int team = registry().get<mge::Selectable>(entity).team;
                    m_shots.push_back(
                        {at.position + glm::vec3(0, high, 0), to + glm::vec3(0, aim, 0), team, kills});
                    if (kills) {
                        dead.push_back(fighter.target);
                        m_kills += team == kPlayer ? 1 : 0;
                    }
                }
            } else if (const auto* agent = registry().tryGet<mge::NavAgent>(entity)) {
                way = agent->velocity;
            }
            if (glm::length(way) > 0.3f) {
                const float turn = std::remainder(std::atan2(way.x, way.y) - fighter.yaw, 6.2831853f);
                fighter.yaw += turn * std::min(dt * 12.0f, 1.0f);
            }
        });
        for (const Entity entity : dead) {
            if (registry().get<Fighter>(entity).kind == Kind::Tower) {
                m_towers.erase(std::remove(m_towers.begin(), m_towers.end(), entity), m_towers.end());
                m_orders.setCost(glm::ivec2(ground(registry().get<Transform>(entity))), 1.0f);
            }
            registry().destroy(entity);
        }
    }

    void Game::step(float dt) {
        if (won() || lost()) {
            return;
        }
        m_time += dt;
        m_world.run(mge::SystemPhase::Fixed, dt);
        fight(dt);

        m_training += dt;
        if (m_training >= kTrainSeconds) {
            m_training = 0.0f;
            if (!lost() && soldiers(kPlayer).size() < kMostSoldiers) {
                train(kPlayer, kBaseAt, 1);
            }
        }
        m_raid += dt;
        if (m_raid >= kRaidSeconds && !won()) {
            m_raid = 0.0f;
            const Entity tower = m_towers[m_raids++ % m_towers.size()];
            const glm::vec2 from = ground(registry().get<Transform>(tower));
            std::vector<Entity> raiders;
            for (const Entity entity : soldiers(kEnemy)) {
                if (glm::distance(ground(registry().get<Transform>(entity)), from) < 7.0f) {
                    raiders.push_back(entity);
                }
            }
            mge::GroupOrders::Options options;
            options.formation = mge::Formation::Wedge;
            m_orders.move(registry(), raiders, {kBaseAt.x + 3.0f, 0.0f, kBaseAt.y - 3.0f}, options);
            train(kEnemy, from, 3);
        }
    }

    void Game::autopilot() {
        m_thinking -= 1.0f / 60.0f;
        if (m_thinking > 0.0f || won() || lost()) {
            return;
        }
        m_thinking = 4.0f;
        const std::vector<Entity> all = soldiers(kPlayer);
        glm::vec2 middle(0.0f);
        for (const Entity entity : all) {
            middle += ground(registry().get<Transform>(entity)) / static_cast<float>(all.size());
        }
        mge::GroupOrders::Options options;
        options.formation = mge::Formation::Line;
        options.spacing = 1.1f;
        if (all.size() < 12) { // Too few: they wait at home
            m_orders.move(registry(), all, {kBaseAt.x + 5.0f, 0.0f, kBaseAt.y - 5.0f}, options);
            return;
        }
        const auto distance = [&](Entity tower) {
            return glm::distance(ground(registry().get<Transform>(tower)), middle);
        };
        const Entity next = *std::min_element(m_towers.begin(), m_towers.end(),
                                              [&](Entity a, Entity b) { return distance(a) < distance(b); });
        m_orders.move(registry(), all, registry().get<Transform>(next).position, options);
    }

} // namespace outpost
