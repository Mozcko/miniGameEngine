#include <mge/physics/RotatingBodies2D.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace mge {

    namespace {

        // The same numbers as in RotatingBodies.cpp, where they are explained. Lengths are in units.
        constexpr float kSpeculativeDistance = 0.02f;
        constexpr float kMaxPushSpeed = 3.0f;
        constexpr float kContactFrequency = 30.0f;
        constexpr float kContactDamping = 10.0f;
        constexpr float kSettlingSpeed = 40.0f;
        constexpr float kRollingDamping = 2.0f;
        constexpr float kRockingDamping = 8.0f;
        constexpr float kSamePoint = 0.03f;
        constexpr float kSameNormal = 0.95f;
        constexpr float kMaxHashCells = 64.0f;
        constexpr float kMaxTiles = 16384.0f;
        constexpr float kMaxTurn = 0.7f;
        constexpr float kGroundNormal = 0.7f;
        constexpr float kMaxNormalSlope = 0.3f;
        constexpr float kSupportMoves = 1e-4f;
        constexpr std::uint32_t kTileTurns = 16;
        // Overlaps up to this mean nothing: a resting shape has them
        constexpr float kSlop = 0.02f;
        // A one-way platform holds what is this much into it, or was already on it
        constexpr float kOneWayDepth = 0.05f;

        bool precedes(Entity a, Entity b) {
            return a.index != b.index ? a.index < b.index : a.generation < b.generation;
        }
        // The ground comes after every body
        bool precedes(Entity a, Entity b, Entity otherA, Entity otherB) {
            if (a != otherA) {
                return precedes(a, otherA);
            }
            return b != otherB && b != kNullEntity && (otherB == kNullEntity || precedes(b, otherB));
        }

        bool touch(const Rect2& a, const Rect2& b) {
            return a.min.x <= b.max.x && b.min.x <= a.max.x && a.min.y <= b.max.y && b.min.y <= a.max.y;
        }

    } // namespace

    void RotatingBodies2D::step(Registry& registry, CollisionWorld2D& colliders,
                                const TileCollisionMap* tiles, const Physics2DSettings& settings, float dt,
                                Joints2D* joints) {
        collect(registry, colliders, settings, dt);
        m_disturbed.clear();
        if (joints) {
            joints->begin(m_frames, m_disturbed);
        }
        reserve();
        wakeChanged(tiles, settings);
        findPairs(settings, dt);
        if (joints) {
            const auto& separated = joints->separated();
            const auto joined = [&](const auto& pair) {
                return std::binary_search(separated.begin(), separated.end(), pair);
            };
            m_pairs.erase(std::remove_if(m_pairs.begin(), m_pairs.end(), joined), m_pairs.end());
        }
        wakeTouched(settings, dt);
        prepareBodies(settings);
        findContacts(tiles, settings, dt);

        const int substeps = std::max(settings.substeps, 1);
        const float h = dt / static_cast<float>(substeps);
        const float maxPush = kMaxPushSpeed * settings.unit;
        prepareContacts(h);
        if (joints) {
            joints->prepare(m_frames, m_moving, h);
        }
        for (int i = 0; i < substeps; ++i) {
            integrateVelocities(h, settings.maxSpeed);
            if (joints) {
                joints->warmStart(m_moving);
            }
            warmStart();
            if (joints) {
                joints->solve(m_moving, true);
            }
            solve(h, true, maxPush);
            integratePositions(h);
            if (joints) {
                joints->solve(m_moving, false);
                joints->measure();
            }
            solve(h, false, maxPush);
        }
        bounce(settings);
        if (joints) {
            joints->finish(m_moving, substeps);
        }
        finish(colliders, tiles, dt);
        fallAsleep(tiles, settings, dt, joints);
        remember();
    }

    // Room for a usual heap of these bodies, so that memory isn't allocated little by little as it settles
    void RotatingBodies2D::reserve() {
        const std::size_t bodies = m_solids.capacity();
        m_moving.reserve(bodies + 1);
        m_islands.reserve(bodies + 1);
        m_sleepers.reserve(bodies);
        m_supports.reserve(bodies);
        m_woken.reserve(bodies);
        m_disturbed.reserve(bodies);
        m_large.reserve(bodies);
        m_hash.reserve(bodies);
        m_nearFixed.reserve(bodies);
        m_pairs.reserve(4 * bodies);
        m_contacts.reserve(4 * bodies);
        m_remembered.reserve(m_contacts.capacity());
        m_newlyRemembered.reserve(m_contacts.capacity());
    }

    void RotatingBodies2D::collect(Registry& registry, const CollisionWorld2D& colliders,
                                   const Physics2DSettings& settings, float dt) {
        m_solids.clear();
        m_frames.clear();
        const float unit = settings.unit;
        colliders.each([&](const CollisionWorld2D::Placed& placed) {
            const Collider2D& collider = placed.collider;
            if (!collider.enabled || collider.isTrigger) {
                return;
            }
            Solid solid;
            solid.collider = &collider;
            solid.transform = registry.tryGet<Transform>(placed.entity);
            RigidBody2D* body = solid.transform ? registry.tryGet<RigidBody2D>(placed.entity) : nullptr;
            glm::vec2 position = placed.position;
            float angle = placed.angle;
            if (body) {
                body->grounded = body->grounded && body->sleeping; // Still what it was
                body->previousPosition = position;
                body->previousAngle = angle;
            }
            if (body && body->mass > 0.0f) {
                solid.body = body;
            } else {
                if (body) {
                    body->velocity = glm::vec2(0.0f);
                }
                // It is already where the game put it. It starts from where it was, unless it is a jump.
                const float turned = wrapped2D(placed.angle - placed.previousAngle);
                solid.moves = (position != placed.previous || turned != 0.0f) &&
                              glm::length(position - placed.previous) <= settings.maxSpeed * dt;
                if (solid.moves) {
                    position = placed.previous;
                    angle = placed.previousAngle;
                }
            }
            solid.hull = Hull2D::of(collider.at(position, angle));
            solid.reach = solid.hull.bounds();

            solid.inner = solid.hull.count > 1 ? 1e30f : solid.hull.radius;
            for (std::uint32_t i = 0; i < solid.hull.count; ++i) {
                solid.outer = std::max(solid.outer, glm::length(solid.hull.points[i] - solid.hull.center) +
                                                        solid.hull.radius);
                if (solid.hull.count > 1) {
                    solid.inner = std::min(solid.inner, glm::dot(solid.hull.points[i] - solid.hull.center,
                                                                 solid.hull.normal(i)) +
                                                            solid.hull.radius);
                }
            }
            m_solids.push_back(solid);
            m_frames.push_back({placed.entity, position, solid.hull.center, angle});

            // Motion of the ones that don't answer to impulses
            const float slack = kSpeculativeDistance * unit;
            glm::vec2 motion(0.0f);
            if (solid.body) {
                motion = solid.body->velocity * dt;
            } else if (solid.moves) {
                motion = placed.position - placed.previous;
            }
            Rect2& reach = m_solids.back().reach;
            const float turning = collider.rotates && solid.body ? std::abs(solid.body->angularVelocity) *
                                                                       dt * (solid.outer - solid.inner)
                                                                 : 0.0f;
            reach.min += glm::min(motion, glm::vec2(0.0f)) - (slack + turning);
            reach.max += glm::max(motion, glm::vec2(0.0f)) + (slack + turning);
        });

        m_moving.assign(m_solids.size() + 1, SolverBody2D{});
        std::size_t i = 0;
        colliders.each([&](const CollisionWorld2D::Placed& placed) {
            if (!placed.collider.enabled || placed.collider.isTrigger) {
                return;
            }
            if (m_solids[i].moves) {
                const float turned = wrapped2D(placed.angle - placed.previousAngle);
                const glm::vec2 center = Hull2D::of(placed.collider.at(placed.position, placed.angle)).center;
                m_moving[i].velocity = (center - m_frames[i].center) / dt;
                m_moving[i].spin = turned / dt;
            }
            ++i;
        });
    }

    // --- Sleep ---

    std::uint32_t RotatingBodies2D::tilesAround(const TileCollisionMap* tiles, const Hull2D& hull,
                                                float slop) const {
        if (!tiles || !tiles->shape) {
            return 0;
        }
        const Rect2 box = hull.bounds();
        const glm::ivec2 low(glm::floor((box.min - slop) / tiles->tileSize));
        const glm::ivec2 high(glm::floor((box.max + slop) / tiles->tileSize));
        std::uint32_t hash = 2166136261u;
        for (int y = low.y; y <= high.y; ++y) {
            for (int x = low.x; x <= high.x; ++x) {
                const TileShape shape = tiles->shape({x, y});
                const auto part = static_cast<std::uint32_t>(shape.kind) +
                                  static_cast<std::uint32_t>(shape.leftHeight * 1000.0f) * 8u +
                                  static_cast<std::uint32_t>(shape.rightHeight * 1000.0f) * 8192u;
                hash = (hash ^ part) * 16777619u;
            }
        }
        return hash;
    }

    bool RotatingBodies2D::wakeMarked() {
        if (m_woken.empty()) {
            return false;
        }
        std::sort(m_woken.begin(), m_woken.end());
        const auto woke = [&](const auto& entry) {
            return entry.island != 0 && std::binary_search(m_woken.begin(), m_woken.end(), entry.island);
        };
        for (const Sleeper& sleeper : m_sleepers) {
            if (!woke(sleeper)) {
                continue;
            }
            const auto frame = std::lower_bound(
                m_frames.begin(), m_frames.end(), sleeper.entity,
                [](const Joints2D::Frame& f, Entity entity) { return precedes(f.entity, entity); });
            if (frame != m_frames.end() && frame->entity == sleeper.entity) {
                Solid& solid = m_solids[static_cast<std::size_t>(frame - m_frames.begin())];
                solid.asleep = false;
                if (solid.body) {
                    solid.body->wake();
                }
            }
        }
        m_sleepers.erase(std::remove_if(m_sleepers.begin(), m_sleepers.end(), woke), m_sleepers.end());
        m_supports.erase(std::remove_if(m_supports.begin(), m_supports.end(), woke), m_supports.end());
        for (Remembered& old : m_remembered) {
            old.island = woke(old) ? 0 : old.island;
        }
        m_woken.clear();
        return true;
    }

    void RotatingBodies2D::wakeChanged(const TileCollisionMap* tiles, const Physics2DSettings& settings) {
        const bool all = settings.gravity != m_gravity || settings.sleepVelocity <= 0.0f;
        m_gravity = settings.gravity;
        m_turn = (m_turn + 1) % kTileTurns;

        for (const std::uint32_t i : m_disturbed) {
            if (m_solids[i].body && !m_solids[i].body->sleeping) {
                m_solids[i].body->wake();
            }
        }
        std::size_t next = 0;
        for (std::size_t i = 0; i < m_solids.size(); ++i) {
            const Entity entity = m_frames[i].entity;
            for (; next < m_sleepers.size() && precedes(m_sleepers[next].entity, entity); ++next) {
                wake(m_sleepers[next].island); // This one was removed
            }
            const bool known = next < m_sleepers.size() && m_sleepers[next].entity == entity;
            RigidBody2D* body = m_solids[i].body;
            if (!known) {
                if (body) {
                    body->sleeping = false;
                }
                continue;
            }
            const Sleeper& sleeper = m_sleepers[next++];
            const bool disturbed = std::find(m_disturbed.begin(), m_disturbed.end(),
                                             static_cast<std::uint32_t>(i)) != m_disturbed.end();
            if (all || disturbed || !body || !body->sleeping || !body->canSleep ||
                body->velocity != glm::vec2(0.0f) || body->angularVelocity != 0.0f ||
                m_frames[i].position != sleeper.position ||
                std::abs(wrapped2D(m_frames[i].angle - sleeper.angle)) > kSupportMoves ||
                (i % kTileTurns == m_turn &&
                 tilesAround(tiles, m_solids[i].hull, kSlop * settings.unit) != sleeper.tiles)) {
                wake(sleeper.island);
            }
            m_solids[i].asleep = true;
        }
        for (; next < m_sleepers.size(); ++next) {
            wake(m_sleepers[next].island);
        }
        for (const Support& support : m_supports) {
            const auto frame = std::lower_bound(
                m_frames.begin(), m_frames.end(), support.entity,
                [](const Joints2D::Frame& f, Entity entity) { return precedes(f.entity, entity); });
            const bool same = frame != m_frames.end() && frame->entity == support.entity &&
                              !m_solids[static_cast<std::size_t>(frame - m_frames.begin())].moves &&
                              frame->position == support.position && frame->angle == support.angle;
            if (!same) {
                wake(support.island);
            }
        }
        wakeMarked();
    }

    void RotatingBodies2D::findPairs(const Physics2DSettings& settings, float) {
        const float cell = 2.0f * settings.unit;
        if (m_hash.cellSize() != cell) {
            m_hash = SpatialHash(cell);
        }
        m_hash.clear();
        m_large.clear();
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            const Rect2& box = m_solids[i].reach;
            const glm::vec2 cells = box.size() / cell + 1.0f;
            if (cells.x * cells.y > kMaxHashCells) {
                m_large.push_back(i);
            } else {
                m_hash.insert(i, Aabb(glm::vec3(box.min, 0.25f * cell), glm::vec3(box.max, 0.5f * cell)));
            }
        }
        m_hash.computePairs(m_pairs);
        for (std::size_t n = 0; n < m_large.size(); ++n) {
            const std::uint32_t large = m_large[n];
            for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
                // A pair of large ones once
                const bool counted = i <= large && std::binary_search(m_large.begin(), m_large.end(), i);
                if (!counted && touch(m_solids[i].reach, m_solids[large].reach)) {
                    m_pairs.emplace_back(std::min(i, large), std::max(i, large));
                }
            }
        }
        const auto ignored = [&](const auto& pair) {
            const Solid& a = m_solids[pair.first];
            const Solid& b = m_solids[pair.second];
            if (!a.body && !b.body) {
                return true;
            }
            return (a.body && (a.collider->mask & b.collider->layer) == 0) ||
                   (b.body && (b.collider->mask & a.collider->layer) == 0);
        };
        m_pairs.erase(std::remove_if(m_pairs.begin(), m_pairs.end(), ignored), m_pairs.end());
        std::sort(m_pairs.begin(), m_pairs.end());
    }

    void RotatingBodies2D::wakeTouched(const Physics2DSettings& settings, float dt) {
        if (m_sleepers.empty()) {
            return;
        }
        for (const auto& [a, b] : m_pairs) {
            if (m_solids[a].asleep == m_solids[b].asleep) {
                continue;
            }
            const std::uint32_t sleeping = m_solids[a].asleep ? a : b;
            const Solid& other = m_solids[m_solids[a].asleep ? b : a];
            if ((other.body || other.moves) && collide(a, b, settings, dt).count > 0) {
                const auto sleeper = std::lower_bound(
                    m_sleepers.begin(), m_sleepers.end(), m_frames[sleeping].entity,
                    [](const Sleeper& s, Entity entity) { return precedes(s.entity, entity); });
                wake(sleeper->island);
            }
        }
        wakeMarked();
    }

    std::uint32_t RotatingBodies2D::rootOf(std::uint32_t body) {
        while (m_islands[body].parent != body) {
            m_islands[body].parent = m_islands[m_islands[body].parent].parent;
            body = m_islands[body].parent;
        }
        return body;
    }

    void RotatingBodies2D::fallAsleep(const TileCollisionMap* tiles, const Physics2DSettings& settings,
                                      float dt, const Joints2D* joints) {
        m_islands.assign(m_solids.size() + 1, Island{});
        const float still = settings.sleepVelocity * settings.unit;
        if (still <= 0.0f) {
            return;
        }
        for (const Contact& contact : m_contacts) {
            if (contact.peakImpulse > 0.0f) {
                m_islands[contact.a].touching = m_islands[contact.b].touching = true;
            }
        }
        bool any = false;
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            Island& island = m_islands[i];
            island.parent = i;
            if (isFixed(i)) {
                island.restless = m_solids[i].moves;
                continue;
            }
            RigidBody2D& body = *m_solids[i].body;
            const float size = m_solids[i].outer;
            const float speed = glm::length(body.velocity) + std::abs(body.angularVelocity) * size;
            const glm::vec2 position(m_solids[i].transform->position);
            const float angle = m_frames[i].angle + m_moving[i].turned;
            const float turned = wrapped2D(angle - body.restAngle);
            const glm::vec2 away = position - body.restPosition;
            const float strayed = glm::length(away) + std::abs(turned) * size;
            const float dragged = strayed - still * settings.sleepDelay;
            if (dragged > 0.0f) {
                const float part = dragged / strayed;
                body.restPosition += away * part;
                body.restAngle = wrapped2D(body.restAngle + turned * part);
            }
            const float slowness = 1.0f - speed / (kSettlingSpeed * still);
            if (island.touching && body.canSleep && slowness > 0.0f) {
                const float damping = dragged > 0.0f ? kRollingDamping : kRockingDamping;
                body.angularVelocity /= 1.0f + dt * damping * slowness;
            }
            const bool leaves = dragged > still * dt;
            body.restTime = leaves ? 0.0f : body.restTime + dt;
            island.restless = !body.canSleep || body.restTime < settings.sleepDelay;
            any = any || !island.restless;
        }
        if (!any) {
            return;
        }

        const auto connect = [&](std::uint32_t a, std::uint32_t b, bool holds) {
            const bool fixedA = a == ground() || isFixed(a);
            const bool fixedB = b == ground() || isFixed(b);
            if (fixedA && fixedB) {
                return;
            }
            Island& root = m_islands[rootOf(fixedA ? b : a)];
            if (fixedA || fixedB) {
                root.restless = root.restless || m_islands[fixedA ? a : b].restless;
                root.supported = root.supported || holds;
                return;
            }
            Island& other = m_islands[rootOf(b)];
            root.restless = root.restless || other.restless;
            root.supported = root.supported || other.supported;
            other.parent = root.parent;
        };
        for (const Contact& contact : m_contacts) {
            connect(contact.a, contact.b, contact.peakImpulse > 0.0f);
        }
        if (joints) {
            for (const Joints2D::Link& link : joints->links()) {
                connect(link.a, link.b, true);
                if (link.turning) {
                    m_islands[rootOf(link.a != ground() && !isFixed(link.a) ? link.a : link.b)].restless =
                        true;
                }
            }
        }

        any = false;
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            if (isFixed(i)) {
                continue;
            }
            Island& root = m_islands[rootOf(i)];
            if (root.restless || !root.supported) {
                continue;
            }
            if (root.id == 0) {
                root.id = ++m_lastIsland;
            }
            m_islands[i].id = root.id;
            any = true;
        }
        if (!any) {
            return;
        }
        const auto support = [&](std::uint32_t a, std::uint32_t b) {
            if (m_islands[a].id == 0) {
                std::swap(a, b);
            }
            if (m_islands[a].id != 0 && b != ground() && isFixed(b)) {
                m_supports.push_back(
                    {m_frames[b].entity, m_islands[a].id, m_frames[b].position, m_frames[b].angle});
            }
        };
        for (const Contact& contact : m_contacts) {
            support(contact.a, contact.b);
        }
        if (joints) {
            for (const Joints2D::Link& link : joints->links()) {
                support(link.a, link.b);
            }
        }
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            if (m_islands[i].id == 0) {
                continue;
            }
            RigidBody2D& body = *m_solids[i].body;
            body.velocity = glm::vec2(0.0f);
            body.angularVelocity = 0.0f;
            body.sleeping = true;
            const glm::vec2 position(m_solids[i].transform->position);
            const float angle = m_solids[i].collider->rotates
                                    ? wrapped2D(m_frames[i].angle + m_moving[i].turned)
                                    : m_frames[i].angle;
            const Hull2D hull = Hull2D::of(m_solids[i].collider->at(position, angle));
            m_sleepers.push_back({m_frames[i].entity, m_islands[i].id, position, angle,
                                  tilesAround(tiles, hull, kSlop * settings.unit)});
        }
        std::sort(m_sleepers.begin(), m_sleepers.end(),
                  [](const Sleeper& a, const Sleeper& b) { return precedes(a.entity, b.entity); });
    }

    // --- Contacts ---

    void RotatingBodies2D::prepareBodies(const Physics2DSettings& settings) {
        for (std::size_t i = 0; i < m_solids.size(); ++i) {
            const Solid& solid = m_solids[i];
            if (isFixed(static_cast<std::uint32_t>(i))) {
                continue;
            }
            SolverBody2D& moving = m_moving[i];
            moving.velocity = solid.body->velocity;
            moving.inverseMass = 1.0f / solid.body->mass;
            moving.acceleration = settings.gravity * solid.body->gravityScale;
            moving.linearDamping = solid.body->linearDamping;
            if (solid.collider->rotates) {
                const float inertia = solid.body->mass * unitInertia(solid.hull);
                moving.inverseInertia = inertia > 0.0f ? 1.0f / inertia : 0.0f;
                moving.spin = solid.body->angularVelocity;
                moving.angularDamping = solid.body->angularDamping;
            }
        }
    }

    Manifold2D RotatingBodies2D::collide(std::uint32_t a, std::uint32_t b, const Physics2DSettings& settings,
                                         float dt) const {
        const Solid& solidA = m_solids[a];
        const Solid& solidB = m_solids[b];
        const auto velocityOf = [&](std::uint32_t i) {
            return m_solids[i].body ? m_solids[i].body->velocity : m_moving[i].velocity;
        };
        const auto spinOf = [&](std::uint32_t i) {
            return !m_solids[i].body               ? m_moving[i].spin
                   : m_solids[i].collider->rotates ? m_solids[i].body->angularVelocity
                                                   : 0.0f;
        };
        const float turning = std::abs(spinOf(a)) * (solidA.outer - solidA.inner) +
                              std::abs(spinOf(b)) * (solidB.outer - solidB.inner);
        const float speed = glm::length(velocityOf(b) - velocityOf(a)) + turning;
        const float margin = kSpeculativeDistance * settings.unit + speed * dt;
        const float slop = kSlop * settings.unit;
        Manifold2D manifold = collideHulls(solidA.hull, solidB.hull, margin, slop);
        if (solidA.hull.radius <= 0.0f || solidB.hull.radius <= 0.0f) {
            return manifold;
        }
        // Between round shapes, the normal of the middle of the step rather than of its start
        for (std::uint32_t i = 0; i < manifold.count; ++i) {
            Manifold2D::Point& point = manifold.points[i];
            const float gap = point.separation * 0.5f;
            const glm::vec2 coreA = point.position - manifold.normal * (solidA.hull.radius + gap);
            const glm::vec2 coreB = point.position + manifold.normal * (solidB.hull.radius + gap);
            const glm::vec2 between = velocityOf(b) + spin2D(coreB - solidB.hull.center) * spinOf(b) -
                                      velocityOf(a) - spin2D(coreA - solidA.hull.center) * spinOf(a);
            const glm::vec2 slide =
                (between - manifold.normal * glm::dot(between, manifold.normal)) * (0.5f * dt);
            const float distance = solidA.hull.radius + solidB.hull.radius + point.separation;
            if (manifold.count == 1 && glm::length(slide) < kMaxNormalSlope * distance) {
                manifold.normal = glm::normalize(manifold.normal * distance + slide);
                point.position = coreA + manifold.normal * (solidA.hull.radius + gap);
            }
        }
        return manifold;
    }

    std::pair<const RotatingBodies2D::Remembered*, const RotatingBodies2D::Remembered*>
    RotatingBodies2D::rememberedOf(Entity a, Entity b) const {
        const auto first = std::lower_bound(m_remembered.begin(), m_remembered.end(), std::pair(a, b),
                                            [](const Remembered& r, const auto& pair) {
                                                return precedes(r.a, r.b, pair.first, pair.second);
                                            });
        auto last = first;
        while (last != m_remembered.end() && last->a == a && last->b == b) {
            ++last;
        }
        return {m_remembered.data() + (first - m_remembered.begin()),
                m_remembered.data() + (last - m_remembered.begin())};
    }

    bool RotatingBodies2D::wasOn(std::uint32_t a, std::uint32_t b, const GroundEdge& platform,
                                 float slop) const {
        const auto [first, last] =
            rememberedOf(m_frames[a].entity, b == ground() ? kNullEntity : m_frames[b].entity);
        return std::any_of(first, last, [&](const Remembered& old) {
            return old.oneWay && (b != ground() || std::abs(old.level - platform.from.y) < slop);
        });
    }

    void RotatingBodies2D::findContacts(const TileCollisionMap* tiles, const Physics2DSettings& settings,
                                        float dt) {
        m_contacts.clear();
        m_nearFixed.clear();
        const float slop = kSlop * settings.unit;
        const float reach = kSpeculativeDistance * settings.unit;
        const float depth = kOneWayDepth * settings.unit;
        std::size_t next = 0;
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            for (; next < m_pairs.size() && m_pairs[next].first == i; ++next) {
                const auto [a, b] = m_pairs[next];
                if (isFixed(a) && isFixed(b)) {
                    continue;
                }
                const std::uint32_t fixed = isFixed(a) ? a : b;
                const std::uint32_t other = isFixed(a) ? b : a;
                const Solid& platform = m_solids[fixed];
                if (isFixed(fixed) && platform.collider->oneWay && platform.hull.count == 4) {
                    const GroundEdge top =
                        GroundEdge::alone(platform.hull.points[0], platform.hull.points[1], true);
                    if (heightOver(top, m_solids[other].hull) < -depth && !wasOn(a, b, top, slop)) {
                        continue;
                    }
                    const glm::vec2 between = m_solids[other].body->velocity - m_moving[fixed].velocity;
                    const float turning =
                        (std::abs(m_moving[fixed].spin) + std::abs(m_solids[other].body->angularVelocity)) *
                        m_solids[other].outer;
                    Manifold2D manifold = collideGround(top, m_solids[other].hull,
                                                        reach + (glm::length(between) + turning) * dt, slop);
                    if (fixed == b) {
                        manifold.normal = -manifold.normal;
                    }
                    addContacts(a, b, manifold, &top);
                    continue;
                }
                if (isFixed(fixed)) {
                    m_nearFixed.emplace_back(other, fixed);
                }
                addContacts(a, b, collide(a, b, settings, dt), nullptr);
            }
            if (!tiles || isFixed(i)) {
                continue;
            }
            const Solid& solid = m_solids[i];
            const glm::vec2 count = solid.reach.size() / tiles->tileSize + 1.0f;
            findGround(*tiles, count.x * count.y > kMaxTiles ? solid.hull.bounds() : solid.reach, m_edges);
            const float turning = solid.collider->rotates
                                      ? std::abs(solid.body->angularVelocity) * (solid.outer - solid.inner)
                                      : 0.0f;
            const float margin = reach + (glm::length(solid.body->velocity) + turning) * dt;
            for (const GroundEdge& edge : m_edges) {
                if (edge.oneWay && heightOver(edge, solid.hull) < -depth && !wasOn(i, ground(), edge, slop)) {
                    continue;
                }
                Manifold2D manifold = collideGround(edge, solid.hull, margin, slop);
                manifold.normal = -manifold.normal;
                addContacts(i, ground(), manifold, edge.oneWay ? &edge : nullptr);
            }
        }
        // Those of a body with the ground come from several edges
        for (std::size_t first = 0, last = 0; first < m_contacts.size(); first = last) {
            while (last < m_contacts.size() && m_contacts[last].a == m_contacts[first].a &&
                   m_contacts[last].b == m_contacts[first].b) {
                ++last;
            }
            recall(first, settings);
        }
    }

    void RotatingBodies2D::addContacts(std::uint32_t a, std::uint32_t b, const Manifold2D& manifold,
                                       const GroundEdge* oneWay) {
        const RigidBody2D* bodyA = m_solids[a].body;
        const RigidBody2D* bodyB = b == ground() ? nullptr : m_solids[b].body;
        const RigidBody2D& one = bodyA ? *bodyA : *bodyB;
        for (std::uint32_t i = 0; i < manifold.count; ++i) {
            const Manifold2D::Point& point = manifold.points[i];
            Contact contact;
            contact.a = a;
            contact.b = b;
            contact.normal.axis = manifold.normal;
            contact.tangent.axis = spin2D(manifold.normal);
            contact.offsetA = point.position - m_frames[a].center;
            contact.offsetB = b == ground() ? point.position : point.position - m_frames[b].center;
            contact.coreA = contact.offsetA - manifold.normal * m_solids[a].hull.radius;
            contact.coreB = contact.offsetB;
            if (b != ground()) {
                contact.coreB += manifold.normal * m_solids[b].hull.radius;
            }
            contact.separation = point.separation;
            contact.friction = bodyA && bodyB ? std::sqrt(bodyA->friction * bodyB->friction) : one.friction;
            contact.restitution =
                bodyA && bodyB ? std::min(bodyA->restitution, bodyB->restitution) : one.restitution;
            contact.oneWay = oneWay != nullptr;
            contact.level = oneWay ? oneWay->from.y : 0.0f;
            m_contacts.push_back(contact);
        }
    }

    void RotatingBodies2D::recall(std::size_t first, const Physics2DSettings& settings) {
        const std::uint32_t a = m_contacts[first].a;
        const std::uint32_t b = m_contacts[first].b;
        const auto [begin, end] =
            rememberedOf(m_frames[a].entity, b == ground() ? kNullEntity : m_frames[b].entity);
        if (begin == end) {
            return;
        }
        const float same = kSamePoint * settings.unit;
        for (std::size_t i = first; i < m_contacts.size() && m_contacts[i].a == a && m_contacts[i].b == b;
             ++i) {
            Contact& contact = m_contacts[i];
            const glm::vec2 localA = rotated2D(contact.offsetA, -m_frames[a].angle);
            const glm::vec2 localB =
                b == ground() ? contact.offsetB : rotated2D(contact.offsetB, -m_frames[b].angle);
            const Remembered* found = nullptr;
            float nearest = same * same;
            for (const Remembered* old = begin; old != end; ++old) {
                if (glm::dot(old->normal, contact.normal.axis) < kSameNormal) {
                    continue;
                }
                const glm::vec2 da = old->localA - localA;
                const glm::vec2 db = old->localB - localB;
                const float distance = std::min(glm::dot(da, da), glm::dot(db, db));
                if (distance < nearest) {
                    nearest = distance;
                    found = old;
                }
            }
            if (found) {
                contact.normal.impulse = found->normalImpulse;
                contact.tangent.impulse = found->tangentImpulse;
            }
        }
    }

    void RotatingBodies2D::prepareContacts(float h) {
        for (Contact& contact : m_contacts) {
            const SolverBody2D& a = m_moving[contact.a];
            const SolverBody2D& b = m_moving[contact.b];
            for (Row* row : {&contact.normal, &contact.tangent}) {
                row->turnA = cross2D(contact.offsetA, row->axis);
                row->turnB = cross2D(contact.offsetB, row->axis);
                const float inverse = a.inverseMass + b.inverseMass +
                                      row->turnA * row->turnA * a.inverseInertia +
                                      row->turnB * row->turnB * b.inverseInertia;
                row->mass = inverse > 0.0f ? 1.0f / inverse : 0.0f;
            }
            contact.approach = relativeVelocity(contact, contact.normal);
        }
        // The points between two bodies share the stiffness, as in RotatingBodies::prepareContacts
        const float frequency = std::min(kContactFrequency, 0.25f / h);
        for (std::size_t first = 0, last = 0; first < m_contacts.size(); first = last) {
            const Contact& pair = m_contacts[first];
            while (last < m_contacts.size() && m_contacts[last].a == pair.a && m_contacts[last].b == pair.b) {
                ++last;
            }
            const float inverseA = m_moving[pair.a].inverseMass;
            const float inverseB = m_moving[pair.b].inverseMass;
            const float shared = inverseA <= 0.0f || inverseB <= 0.0f ? 2.0f * frequency : frequency;
            for (std::size_t i = first; i < last; ++i) {
                float mass = 0.0f;
                for (std::size_t j = first; j < last; ++j) {
                    const float along =
                        std::max(glm::dot(m_contacts[i].normal.axis, m_contacts[j].normal.axis), 0.0f);
                    mass += along * along * m_contacts[j].normal.mass;
                }
                const float excess = std::max(mass * (inverseA + inverseB) - 1.0f, 0.0f);
                m_contacts[i].soft = Softness::of(shared / (1.0f + 1.5f * excess), kContactDamping, h);
            }
        }
    }

    // --- Solving ---

    float RotatingBodies2D::relativeVelocity(const Contact& contact, const Row& row) const {
        const SolverBody2D& a = m_moving[contact.a];
        const SolverBody2D& b = m_moving[contact.b];
        return glm::dot(row.axis, b.velocity - a.velocity) + row.turnB * b.spin - row.turnA * a.spin;
    }

    void RotatingBodies2D::apply(const Contact& contact, const Row& row, float impulse) {
        SolverBody2D& a = m_moving[contact.a];
        SolverBody2D& b = m_moving[contact.b];
        a.velocity -= row.axis * (impulse * a.inverseMass);
        a.spin -= row.turnA * impulse * a.inverseInertia;
        b.velocity += row.axis * (impulse * b.inverseMass);
        b.spin += row.turnB * impulse * b.inverseInertia;
    }

    void RotatingBodies2D::integrateVelocities(float h, float maxSpeed) {
        for (SolverBody2D& body : m_moving) {
            if (body.inverseMass <= 0.0f) {
                continue;
            }
            body.velocity = (body.velocity + body.acceleration * h) / (1.0f + h * body.linearDamping);
            const float speed = glm::length(body.velocity);
            if (speed > maxSpeed) {
                body.velocity *= maxSpeed / speed;
            }
            body.spin /= 1.0f + h * body.angularDamping;
            body.spin = std::clamp(body.spin, -kMaxTurn / h, kMaxTurn / h);
        }
    }

    void RotatingBodies2D::integratePositions(float h) {
        for (SolverBody2D& body : m_moving) {
            body.moved += body.velocity * h;
            if (body.spin != 0.0f) {
                body.turned += body.spin * h;
                body.sine = std::sin(body.turned);
                body.drop = std::cos(body.turned) - 1.0f;
            }
        }
    }

    void RotatingBodies2D::warmStart() {
        for (const Contact& contact : m_contacts) {
            apply(contact, contact.normal, contact.normal.impulse);
            apply(contact, contact.tangent, contact.tangent.impulse);
        }
    }

    void RotatingBodies2D::solve(float h, bool pushOut, float maxPush) {
        for (Contact& contact : m_contacts) {
            const SolverBody2D& a = m_moving[contact.a];
            const SolverBody2D& b = m_moving[contact.b];
            Row& normal = contact.normal;
            const glm::vec2 shift = b.moved - a.moved + b.drift(contact.coreB) - a.drift(contact.coreA);
            const float separation = contact.separation + glm::dot(shift, normal.axis);
            float bias = 0.0f;
            float massScale = 1.0f;
            float impulseScale = 0.0f;
            if (separation > 0.0f) {
                bias = separation / h; // May come closer, but not go through
            } else if (pushOut) {
                bias = std::max(contact.soft.biasRate * separation, -maxPush);
                massScale = contact.soft.massScale;
                impulseScale = contact.soft.impulseScale;
            }
            const float total =
                std::max(normal.impulse * (1.0f - impulseScale) -
                             normal.mass * massScale * (relativeVelocity(contact, normal) + bias),
                         0.0f);
            apply(contact, normal, total - normal.impulse);
            normal.impulse = total;
            contact.peakImpulse = std::max(contact.peakImpulse, total);

            Row& tangent = contact.tangent;
            const float limit = contact.friction * total;
            const float along = std::clamp(
                tangent.impulse - tangent.mass * relativeVelocity(contact, tangent), -limit, limit);
            apply(contact, tangent, along - tangent.impulse);
            tangent.impulse = along;
        }
    }

    void RotatingBodies2D::bounce(const Physics2DSettings& settings) {
        for (Contact& contact : m_contacts) {
            if (contact.restitution <= 0.0f || contact.approach > -settings.restingSpeed ||
                contact.peakImpulse <= 0.0f) {
                continue;
            }
            Row& normal = contact.normal;
            const float leaving = relativeVelocity(contact, normal) + contact.restitution * contact.approach;
            const float total = std::max(normal.impulse - normal.mass * leaving, 0.0f);
            apply(contact, normal, total - normal.impulse);
            normal.impulse = total;
        }
    }

    void RotatingBodies2D::stopAtFixed(const TileCollisionMap* tiles) {
        // Whatever the contacts missed, the center of a body doesn't go through something that can't move
        for (const auto& [index, fixed] : m_nearFixed) {
            SolverBody2D& body = m_moving[index];
            const glm::vec2 motion = body.moved - m_moving[fixed].moved;
            const float length = glm::length(motion);
            const float core = m_solids[index].inner * 0.5f;
            if (length <= core) {
                continue; // The contacts see it coming
            }
            const auto hit = raycastHull(m_solids[fixed].hull, m_frames[index].center, motion / length,
                                         length + core, nullptr);
            if (hit && *hit > 0.0f) {
                body.moved = m_moving[fixed].moved + motion * (std::max(*hit - core, 0.0f) / length);
            }
        }
        if (!tiles) {
            return;
        }
        TileRayOptions options;
        options.oneWay = false;
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            SolverBody2D& body = m_moving[i];
            const float length = glm::length(body.moved);
            const float core = m_solids[i].inner * 0.5f;
            if (isFixed(i) || length <= core) {
                continue;
            }
            const auto hit = raycastTiles(*tiles, m_frames[i].center, body.moved, length + core, options);
            if (hit && hit->distance > 0.0f) {
                body.moved *= std::min(std::max(hit->distance - core, 0.0f) / length, 1.0f);
            }
        }
    }

    void RotatingBodies2D::finish(CollisionWorld2D& colliders, const TileCollisionMap* tiles, float) {
        stopAtFixed(tiles);
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            if (!isFixed(i)) {
                m_solids[i].body->grounded = false;
            }
        }
        for (const Contact& contact : m_contacts) {
            if (contact.peakImpulse <= 0.0f) {
                continue;
            }
            // y down
            if (contact.normal.axis.y > kGroundNormal && !isFixed(contact.a)) {
                m_solids[contact.a].body->grounded = true;
            } else if (contact.normal.axis.y < -kGroundNormal && contact.b != ground() &&
                       !isFixed(contact.b)) {
                m_solids[contact.b].body->grounded = true;
            }
        }
        for (std::uint32_t i = 0; i < m_solids.size(); ++i) {
            Solid& solid = m_solids[i];
            if (isFixed(i)) {
                continue;
            }
            const SolverBody2D& moving = m_moving[i];
            const Joints2D::Frame& frame = m_frames[i];
            solid.body->velocity = moving.velocity;
            float angle = frame.angle;
            const glm::vec2 center = frame.center + moving.moved;
            glm::vec2 position = frame.position + moving.moved;
            if (solid.collider->rotates) {
                solid.body->angularVelocity = moving.spin;
                angle = wrapped2D(frame.angle + moving.turned);
                position =
                    center + (frame.position - frame.center) + moving.drift(frame.position - frame.center);
                solid.transform->rotation =
                    glm::quat(std::cos(angle * 0.5f), 0.0f, 0.0f, std::sin(angle * 0.5f));
            }
            solid.transform->position.x = position.x;
            solid.transform->position.y = position.y;
            colliders.upsert(frame.entity, Collider2D(*solid.collider), position, angle);
        }
    }

    void RotatingBodies2D::remember() {
        m_newlyRemembered.clear();
        bool asleep = false;
        for (const Remembered& old : m_remembered) {
            if (old.island != 0) {
                m_newlyRemembered.push_back(old);
                asleep = true;
            }
        }
        for (const Contact& contact : m_contacts) {
            if (contact.normal.impulse <= 0.0f && !contact.oneWay) {
                continue;
            }
            const bool toGround = contact.b == ground();
            m_newlyRemembered.push_back(
                {m_frames[contact.a].entity, toGround ? kNullEntity : m_frames[contact.b].entity,
                 rotated2D(contact.offsetA, -m_frames[contact.a].angle),
                 toGround ? contact.offsetB : rotated2D(contact.offsetB, -m_frames[contact.b].angle),
                 contact.normal.axis, contact.normal.impulse, contact.tangent.impulse, contact.level,
                 contact.oneWay, std::max(m_islands[contact.a].id, m_islands[contact.b].id)});
        }
        if (asleep) {
            std::sort(m_newlyRemembered.begin(), m_newlyRemembered.end(),
                      [](const Remembered& x, const Remembered& y) { return precedes(x.a, x.b, y.a, y.b); });
        }
        std::swap(m_remembered, m_newlyRemembered);
    }

} // namespace mge
