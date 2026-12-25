#include <mge/physics/SoftBodies.h>

#include <mge/core/Jobs.h>
#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CharacterController.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr float kMaxSpeed = 100.0f; // m/s. Faster ones would cross things.
        constexpr int kStepsBetweenChecks = 16;
        constexpr float kAirDensity = 1.2f; // kg/m³
        // Pull of the links on a particle, as the share of their length that it would move it in a substep
        constexpr float kHighestLoad = 0.5f;
        constexpr float kClothRubbing = 50.0f; // 1/s
        constexpr float kLeaveSpeed = 3.0f;    // m/s, out of what it is inside of when a step begins

        Aabb sweep(const Aabb& a, const Aabb& b) {
            return Aabb(glm::min(a.min, b.min), glm::max(a.max, b.max));
        }

        Aabb grown(const Aabb& box, float by) {
            return Aabb(box.min - glm::vec3(by), box.max + glm::vec3(by));
        }

        // Nearest point of a box around the origin, and which way is out of it
        void nearestOfBox(const glm::vec3& halfExtents, const glm::vec3& position, glm::vec3& point,
                          glm::vec3& normal, float& distance) {
            point = glm::clamp(position, -halfExtents, halfExtents);
            const glm::vec3 out = position - point;
            distance = glm::length(out);
            if (distance > 1e-6f) {
                normal = out / distance;
                return;
            }
            const glm::vec3 depth = halfExtents - glm::abs(position);
            const int axis = depth.x <= depth.y && depth.x <= depth.z ? 0 : depth.y <= depth.z ? 1 : 2;
            normal = glm::vec3(0.0f);
            normal[axis] = position[axis] < 0.0f ? -1.0f : 1.0f;
            point[axis] = normal[axis] * halfExtents[axis];
            distance = -depth[axis];
        }
    } // namespace

    bool softPinPose(Registry& registry, Entity entity, glm::vec3& position, glm::quat& rotation) {
        if (!registry.valid(entity)) {
            return false;
        }
        if (registry.has<Parent>(entity)) {
            return worldPose(registry, entity, position, rotation);
        }
        const Transform* transform = registry.tryGet<Transform>(entity);
        if (transform == nullptr) {
            return false;
        }
        position = transform->position;
        rotation = transform->rotation;
        return true;
    }

    void SoftBodies::findObstacles(Registry& registry, const std::vector<PhysicsWorld::BodyEntry>& bodies,
                                   float dt) {
        m_obstacles.clear();
        const auto add = [&](Obstacle& obstacle, const Aabb& before, const Aabb& after, bool teleported) {
            const glm::vec3 motion = obstacle.after - obstacle.before;
            // Slower than this they don't wake anything up
            const float slow = 0.01f * dt;
            const glm::vec3 turn =
                2.0f * glm::vec3(obstacle.turnedAfter.x, obstacle.turnedAfter.y, obstacle.turnedAfter.z) -
                2.0f * glm::vec3(obstacle.turnedBefore.x, obstacle.turnedBefore.y, obstacle.turnedBefore.z);
            obstacle.moves =
                teleported || glm::dot(motion, motion) > slow * slow || glm::dot(turn, turn) > slow * slow;
            obstacle.bounds = sweep(before, after);
            m_obstacles.push_back(obstacle);
        };

        for (const PhysicsWorld::BodyEntry& entry : bodies) {
            const RigidBody& body = *entry.body;
            if (body.shape == ShapeType::Mesh && !body.mesh) {
                continue;
            }
            Obstacle obstacle;
            obstacle.shape = body.shape;
            obstacle.halfExtents = body.halfExtents;
            obstacle.radius = body.radius;
            obstacle.reach = std::max(0.5f * body.height - body.radius, 0.0f);
            obstacle.mesh = body.mesh.get();
            obstacle.friction = body.friction;
            obstacle.before = body.previousPosition;
            obstacle.after = entry.transform->position;
            if (body.oriented()) {
                obstacle.turnedBefore = body.previousRotation;
                obstacle.turnedAfter = entry.transform->rotation;
            }
            add(obstacle, body.bounds(obstacle.before, obstacle.turnedBefore),
                body.bounds(obstacle.after, obstacle.turnedAfter), entry.moved);
        }

        // Characters count as capsules. previousPosition is where they were before their own last step.
        const auto addCharacter = [&](const glm::vec3& previous, const glm::vec3& feet, float radius,
                                      float height) {
            Obstacle obstacle;
            obstacle.shape = ShapeType::Capsule;
            obstacle.radius = radius;
            obstacle.reach = std::max(0.5f * height - radius, 0.0f);
            obstacle.friction = 0.2f;
            const glm::vec3 middle(0.0f, obstacle.reach + radius, 0.0f);
            obstacle.after = feet + middle;
            // One that is much farther was teleported, or hasn't moved yet
            const glm::vec3 motion = feet - previous;
            obstacle.before = glm::dot(motion, motion) < 1.0f ? previous + middle : obstacle.after;
            const glm::vec3 half(radius, obstacle.reach + radius, radius);
            add(obstacle, Aabb(obstacle.before - half, obstacle.before + half),
                Aabb(obstacle.after - half, obstacle.after + half), false);
        };
        registry.each<CharacterController, Transform>(
            [&](Entity, CharacterController& character, Transform& transform) {
                addCharacter(character.previousPosition, transform.position,
                             std::min(character.halfExtents.x, character.halfExtents.z),
                             2.0f * character.halfExtents.y);
            });
        registry.each<CapsuleCharacterController, Transform>(
            [&](Entity, CapsuleCharacterController& character, Transform& transform) {
                addCharacter(character.previousPosition, transform.position, character.radius,
                             character.height);
            });
    }

    void SoftBodies::addTouch(const Touch& touch) {
        if (m_touchCount == m_touches.size()) {
            if (touch.distance >= m_touches.back().distance) {
                return;
            }
            --m_touchCount;
        }
        std::size_t place = m_touchCount++;
        for (; place > 0 && touch.distance < m_touches[place - 1].distance; --place) {
            m_touches[place] = m_touches[place - 1];
        }
        m_touches[place] = touch;
    }

    void SoftBodies::touchVoxels(const glm::vec3& position, const glm::vec3& way, float reach,
                                 const SolidQuery& voxels) {
        const glm::vec3 around(reach);
        const glm::ivec3 from(glm::floor(glm::min(position, position + way) - around));
        const glm::ivec3 to(glm::floor(glm::max(position, position + way) + around));
        const glm::ivec3 inside(glm::floor(position));
        const float farthest = reach + glm::length(way);
        glm::ivec3 block;
        for (block.y = from.y; block.y <= to.y; ++block.y) {
            for (block.z = from.z; block.z <= to.z; ++block.z) {
                for (block.x = from.x; block.x <= to.x; ++block.x) {
                    if (!voxels(block)) {
                        continue;
                    }
                    Touch touch;
                    const glm::vec3 low(block);
                    if (block != inside) {
                        touch.point = glm::clamp(position, low, low + glm::vec3(1.0f));
                        const glm::vec3 out = position - touch.point;
                        touch.distance = glm::length(out);
                        if (touch.distance > farthest) {
                            continue;
                        }
                        if (touch.distance > 1e-6f) {
                            touch.normal = out / touch.distance;
                        } else {
                            // On its surface: out through the side that it is on
                            const glm::vec3 aside = position - (low + glm::vec3(0.5f));
                            const glm::vec3 size = glm::abs(aside);
                            const int axis = size.y >= size.x && size.y >= size.z ? 1
                                             : size.x >= size.z                   ? 0
                                                                                  : 2;
                            touch.normal = glm::vec3(0.0f);
                            touch.normal[axis] = aside[axis] < 0.0f ? -1.0f : 1.0f;
                        }
                        addTouch(touch);
                        continue;
                    }
                    // Out through the nearest side that is open
                    float best = 2.0f;
                    for (int axis = 0; axis < 3; ++axis) {
                        for (const int side : {-1, 1}) {
                            glm::ivec3 next = block;
                            next[axis] += side;
                            const float depth =
                                side > 0 ? low[axis] + 1.0f - position[axis] : position[axis] - low[axis];
                            if (depth < best && !voxels(next)) {
                                best = depth;
                                touch.normal = glm::vec3(0.0f);
                                touch.normal[axis] = static_cast<float>(side);
                            }
                        }
                    }
                    if (best < 2.0f) {
                        touch.point = position + touch.normal * best;
                        touch.distance = -best;
                        addTouch(touch);
                    }
                }
            }
        }
    }

    void SoftBodies::touchObstacle(const Obstacle& obstacle, const glm::vec3& position, float reach) {
        const glm::vec3 local = glm::conjugate(obstacle.turnedBefore) * (position - obstacle.before);
        // To the world, along with where the point goes
        const auto add = [&](const glm::vec3& point, const glm::vec3& normal, float distance) {
            if (distance > reach) {
                return;
            }
            Touch touch;
            touch.point = obstacle.before + obstacle.turnedBefore * point;
            touch.normal = obstacle.turnedBefore * normal;
            touch.distance = distance;
            touch.motion = obstacle.after + obstacle.turnedAfter * point - touch.point;
            touch.friction = obstacle.friction;
            addTouch(touch);
        };
        switch (obstacle.shape) {
        case ShapeType::Box: {
            glm::vec3 point, normal;
            float distance = 0.0f;
            nearestOfBox(obstacle.halfExtents, local, point, normal, distance);
            add(point, normal, distance);
            break;
        }
        case ShapeType::Sphere:
        case ShapeType::Capsule: {
            glm::vec3 axis(0.0f);
            if (obstacle.shape == ShapeType::Capsule) {
                axis.y = std::clamp(local.y, -obstacle.reach, obstacle.reach);
            }
            const glm::vec3 out = local - axis;
            const float length = glm::length(out);
            const glm::vec3 normal = length > 1e-6f ? out / length : glm::vec3(0.0f, 1.0f, 0.0f);
            add(axis + normal * obstacle.radius, normal, length - obstacle.radius);
            break;
        }
        case ShapeType::Mesh:
            obstacle.mesh->overlapSphere(Sphere{local, reach}, m_triangles, 0.0f, m_candidates);
            for (const ShapeContact& contact : m_triangles) {
                add(contact.point, contact.normal, reach - contact.penetration);
            }
            break;
        }
    }

    bool SoftBodies::prepare(Registry& registry, Work& work, const PhysicsSettings& settings) {
        SoftBody& soft = *work.soft;
        const std::size_t count = soft.positions.size();
        work.free.assign(count, 1.0f);
        work.goals.resize(count);
        work.checking = false;
        soft.velocities.resize(count, glm::vec3(0.0f));

        bool pulled = false;
        for (std::size_t i = 0; i < soft.pins.size();) {
            const SoftPin& pin = soft.pins[i];
            glm::vec3 position(0.0f);
            glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
            if (pin.particle >= count ||
                (!pin.entity.isNull() && !softPinPose(registry, pin.entity, position, rotation))) {
                soft.pins.erase(soft.pins.begin() + static_cast<std::ptrdiff_t>(i));
                pulled = true;
                continue;
            }
            const glm::vec3 goal = position + rotation * pin.offset;
            work.free[pin.particle] = 0.0f;
            work.goals[pin.particle] = goal;
            const glm::vec3 move = goal - soft.positions[pin.particle];
            pulled = pulled || glm::dot(move, move) > 1e-6f;
            ++i;
        }

        if (!soft.canSleep || settings.sleepVelocity <= 0.0f || pulled) {
            soft.wake();
        }
        if (!soft.sleeping) {
            return true;
        }
        if (soft.skippedSteps == 0) {
            soft.previousPositions = soft.positions;
        }
        Aabb bounds;
        for (const glm::vec3& position : soft.positions) {
            bounds.expand(position);
        }
        bounds = grown(bounds, soft.radius + 0.02f);
        for (const Obstacle& obstacle : m_obstacles) {
            if (obstacle.moves && obstacle.bounds.intersects(bounds)) {
                soft.wake();
                return true;
            }
        }
        if (++soft.skippedSteps < kStepsBetweenChecks) {
            return false;
        }
        work.checking = true;
        return true;
    }

    void SoftBodies::findContacts(Work& work, const PhysicsSettings& settings, const SolidQuery& voxels,
                                  float dt) {
        SoftBody& soft = *work.soft;
        work.contacts.clear();
        const glm::vec3 fall = settings.gravity * soft.gravityScale * dt;
        const float slack = soft.radius + 0.25f * std::min(soft.spacing.x, 0.2f);

        Aabb bounds;
        for (std::size_t i = 0; i < soft.positions.size(); ++i) {
            bounds.expand(soft.positions[i]);
            bounds.expand(soft.positions[i] + (soft.velocities[i] + fall) * dt);
        }
        bounds = grown(bounds, slack);
        m_near.clear();
        for (std::size_t i = 0; i < m_obstacles.size(); ++i) {
            if (m_obstacles[i].bounds.intersects(bounds)) {
                m_near.push_back(static_cast<std::uint32_t>(i));
            }
        }
        if (m_near.empty() && !voxels) {
            return;
        }

        // Ropes are also held between their particles
        int places = 1;
        if (soft.rows == 1) {
            places +=
                std::clamp(static_cast<int>(soft.spacing.x / std::max(4.0f * soft.radius, 0.05f)), 1, 4);
        }
        const std::size_t count = soft.positions.size();
        // Room at the start, so that it doesn't grow little by little while it falls over things
        work.contacts.reserve(2 * count * static_cast<std::size_t>(places));
        for (std::size_t i = 0; i < count; ++i) {
            for (int place = 0; place < places; ++place) {
                const bool last = i + 1 == count;
                if (place > 0 && last) {
                    break;
                }
                const float along = static_cast<float>(place) / static_cast<float>(places);
                const std::size_t next = last ? i : i + 1;
                if (work.free[i] == 0.0f && (place == 0 || work.free[next] == 0.0f)) {
                    continue;
                }
                const glm::vec3 position = glm::mix(soft.positions[i], soft.positions[next], along);
                const glm::vec3 velocity = glm::mix(soft.velocities[i], soft.velocities[next], along) + fall;
                const glm::vec3 way = velocity * dt;
                const float distance = glm::length(way);

                m_touchCount = 0;
                if (voxels) {
                    touchVoxels(position, way, slack, voxels);
                }
                const Aabb around =
                    grown(sweep(Aabb(position, position), Aabb(position + way, position + way)), slack);
                for (const std::uint32_t index : m_near) {
                    const Obstacle& obstacle = m_obstacles[index];
                    if (obstacle.bounds.intersects(around)) {
                        const glm::vec3 size = obstacle.bounds.size();
                        const glm::vec3 motion = obstacle.after - obstacle.before;
                        // A turning body moves its corners farther than its center
                        const float turned =
                            1.0f - std::abs(glm::dot(obstacle.turnedBefore, obstacle.turnedAfter));
                        const float swing = std::sqrt(2.0f * std::max(turned, 0.0f)) * glm::length(size);
                        touchObstacle(obstacle, position, slack + distance + glm::length(motion) + swing);
                    }
                }

                // Nearest first. What lies behind the plane of a nearer one can't be reached: it is the next
                // piece of the same surface.
                std::size_t kept = 0;
                for (std::size_t t = 0; t < m_touchCount && kept < 4; ++t) {
                    const Touch touch = m_touches[t];
                    bool hidden = false;
                    for (std::size_t k = 0; k < kept && !hidden; ++k) {
                        hidden = glm::dot(m_touches[k].normal, touch.point - m_touches[k].point) < 1e-4f;
                    }
                    if (hidden) {
                        continue;
                    }
                    m_touches[kept++] = touch;
                    Contact contact;
                    contact.particle = static_cast<std::uint32_t>(i);
                    contact.along = along;
                    contact.normal = touch.normal;
                    contact.offset = glm::dot(touch.normal, touch.point) + soft.radius;
                    contact.motion = touch.motion;
                    contact.friction = std::sqrt(std::max(soft.friction * touch.friction, 0.0f));
                    work.contacts.push_back(contact);
                }
            }
        }
    }

    // Air against each piece, as an acceleration for the whole step. A lot of it only brings the piece to the
    // speed of the air.
    void SoftBodies::blow(Work& work, const glm::vec3& wind, float dt) {
        const SoftBody& soft = *work.soft;
        work.pushes.assign(soft.positions.size(), glm::vec3(0.0f));
        if (soft.drag <= 0.0f) {
            return;
        }
        const auto columns = static_cast<std::size_t>(soft.columns);
        const auto rows = static_cast<std::size_t>(soft.rows);
        const float particleMass = soft.mass / static_cast<float>(soft.positions.size());
        if (rows == 1) {
            const float push =
                0.5f * kAirDensity * soft.drag * 2.0f * soft.radius * soft.spacing.x / particleMass;
            for (std::size_t i = 0; i + 1 < columns; ++i) {
                const glm::vec3 link = soft.positions[i + 1] - soft.positions[i];
                const float squared = glm::dot(link, link);
                glm::vec3 air = wind - 0.5f * (soft.velocities[i] + soft.velocities[i + 1]);
                air -= squared > 1e-12f ? link * (glm::dot(air, link) / squared) : glm::vec3(0.0f);
                const float rate = push * glm::length(air);
                const glm::vec3 acceleration = air * (0.5f * rate / (1.0f + rate * dt));
                work.pushes[i] += acceleration;
                work.pushes[i + 1] += acceleration;
            }
            return;
        }
        const float push = 0.5f * kAirDensity * soft.drag * soft.spacing.x * soft.spacing.y / particleMass;
        for (std::size_t row = 0; row + 1 < rows; ++row) {
            for (std::size_t column = 0; column + 1 < columns; ++column) {
                const std::array<std::size_t, 4> at{row * columns + column, row * columns + column + 1,
                                                    (row + 1) * columns + column,
                                                    (row + 1) * columns + column + 1};
                const glm::vec3 normal = glm::cross(soft.positions[at[3]] - soft.positions[at[0]],
                                                    soft.positions[at[2]] - soft.positions[at[1]]);
                const float size = glm::length(normal);
                if (size < 1e-12f) {
                    continue;
                }
                const glm::vec3 out = normal / size;
                const glm::vec3 air = wind - 0.25f * (soft.velocities[at[0]] + soft.velocities[at[1]] +
                                                      soft.velocities[at[2]] + soft.velocities[at[3]]);
                const float against = glm::dot(air, out);
                const float rate = push * std::abs(against);
                const glm::vec3 acceleration = out * (0.25f * rate * against / (1.0f + rate * dt));
                for (const std::size_t i : at) {
                    work.pushes[i] += acceleration;
                }
            }
        }
    }

    // Brings the links of a chain to their length, all of them at once: a system of equations with three
    // diagonals. `give` = how much one gives way, relative to its particles.
    void SoftBodies::solveChain(Work& work, std::size_t first, std::size_t stride, std::size_t count,
                                float length, float give) {
        std::vector<glm::vec3>& positions = work.soft->positions;
        const std::size_t links = count - 1;
        if (work.links.size() < links) {
            work.links.resize(links);
            work.froms.resize(links);
            work.tos.resize(links);
            work.pull.resize(links);
            work.ratio.resize(links);
        }
        glm::vec3 before(0.0f);
        for (std::size_t i = 0; i < links; ++i) {
            const std::size_t a = first + i * stride;
            const glm::vec3 link = positions[a + stride] - positions[a];
            const float now = glm::length(link);
            work.links[i] = now > 1e-9f ? link / now : before;
            before = work.links[i];
            work.froms[i] = work.links[i];
            work.tos[i] = work.links[i];
            work.pull[i] = now - length;
        }
        // Where the chain bends around something, what pulls towards it moves the particle only along it
        for (std::size_t i = 0; i <= links; ++i) {
            const glm::vec3& wall = work.walls[first + i * stride];
            if (wall == glm::vec3(0.0f)) {
                continue;
            }
            const float next = i < links ? glm::dot(wall, work.links[i]) : 0.0f;
            const float previous = i > 0 ? glm::dot(wall, work.links[i - 1]) : 0.0f;
            if (next - previous < 0.0f) {
                if (i < links) {
                    work.froms[i] -= wall * next;
                }
                if (i > 0) {
                    work.tos[i - 1] -= wall * previous;
                }
            }
        }
        float above = 0.0f; // Of the diagonal
        for (std::size_t i = 0; i < links; ++i) {
            const std::size_t a = first + i * stride;
            const float weightA = work.free[a];
            const float weightB = work.free[a + stride];
            const float diagonal = weightA * glm::dot(work.froms[i], work.froms[i]) +
                                   weightB * glm::dot(work.tos[i], work.tos[i]) + give -
                                   (i > 0 ? above * work.ratio[i - 1] : 0.0f);
            work.pull[i] = (work.pull[i] - (i > 0 ? above * work.pull[i - 1] : 0.0f)) / diagonal;
            above = i + 1 < links ? -weightB * glm::dot(work.tos[i], work.froms[i + 1]) : 0.0f;
            work.ratio[i] = above / diagonal;
        }
        for (std::size_t i = links - 1; i-- > 0;) {
            work.pull[i] -= work.ratio[i] * work.pull[i + 1];
        }
        for (std::size_t i = 0; i < links; ++i) {
            const std::size_t a = first + i * stride;
            const float pull = work.pull[i];
            positions[a] += work.froms[i] * (pull * work.free[a]);
            positions[a + stride] -= work.tos[i] * (pull * work.free[a + stride]);
            work.loads[a] += pull / length;
            work.loads[a + stride] += pull / length;
        }
    }

    // Brings each particle of a chain to the middle between its neighbors, as far as `give` lets it. Also all
    // at once, so that a stiff rod is stiff: these equations have five diagonals.
    void SoftBodies::solveBending(Work& work, std::size_t first, std::size_t stride, std::size_t count,
                                  float give) {
        if (count < 3) {
            return;
        }
        std::vector<glm::vec3>& positions = work.soft->positions;
        const std::size_t bends = count - 2;
        if (work.bends.size() < bends) {
            work.bends.resize(bends);
            work.nearer.resize(bends);
            work.farther.resize(bends);
            work.pivots.resize(bends);
        }
        // L D L^T: `nearer` and `farther` are the two diagonals below that of L
        float diagonal1 = 0.0f, diagonal2 = 0.0f; // Of D, for the one before and the one before that
        for (std::size_t i = 0; i < bends; ++i) {
            const std::size_t a = first + i * stride;
            const std::size_t b = a + stride;
            const std::size_t c = b + stride;
            const float before = i > 0 ? work.nearer[i - 1] : 0.0f;
            const float beforeThat = i > 1 ? work.farther[i - 2] : 0.0f;
            const float diagonal = work.free[a] + 4.0f * work.free[b] + work.free[c] + give -
                                   before * before * diagonal1 - beforeThat * beforeThat * diagonal2;
            glm::vec3 bend = positions[a] - 2.0f * positions[b] + positions[c];
            if (i > 0) {
                bend -= before * work.bends[i - 1];
            }
            if (i > 1) {
                bend -= beforeThat * work.bends[i - 2];
            }
            work.bends[i] = bend;
            const float across = i > 0 ? before * diagonal1 * work.farther[i - 1] : 0.0f;
            work.nearer[i] = (-2.0f * (work.free[b] + work.free[c]) - across) / diagonal;
            work.farther[i] = work.free[c] / diagonal;
            diagonal2 = diagonal1;
            diagonal1 = diagonal;
            work.pivots[i] = diagonal;
        }
        for (std::size_t i = bends; i-- > 0;) {
            work.bends[i] /= work.pivots[i];
            if (i + 1 < bends) {
                work.bends[i] -= work.nearer[i] * work.bends[i + 1];
            }
            if (i + 2 < bends) {
                work.bends[i] -= work.farther[i] * work.bends[i + 2];
            }
        }
        for (std::size_t i = 0; i < bends; ++i) {
            const std::size_t a = first + i * stride;
            const std::size_t b = a + stride;
            const std::size_t c = b + stride;
            positions[a] -= work.bends[i] * work.free[a];
            positions[b] += work.bends[i] * (2.0f * work.free[b]);
            positions[c] -= work.bends[i] * work.free[c];
        }
    }

    // `time` = how much of the step has gone by, at the end of the substep, that is a `share` of it
    void SoftBodies::solveContacts(Work& work, float time, float share) {
        std::vector<glm::vec3>& positions = work.soft->positions;
        for (const Contact& contact : work.contacts) {
            const std::size_t a = contact.particle;
            const std::size_t b = contact.along > 0.0f ? a + 1 : a;
            const glm::vec3 position = glm::mix(positions[a], positions[b], contact.along);
            const float depth = contact.offset + glm::dot(contact.normal, contact.motion * time - position);
            if (depth <= 0.0f) {
                continue;
            }
            if (contact.along == 0.0f) {
                work.walls[a] = contact.normal;
            }
            // Friction holds back as much as `depth` times its coefficient
            const glm::vec3 slip =
                position - glm::mix(work.start[a], work.start[b], contact.along) - contact.motion * share;
            const glm::vec3 across = slip - contact.normal * glm::dot(slip, contact.normal);
            const float distance = glm::length(across);
            const float hold = contact.friction * depth;
            const glm::vec3 move =
                contact.normal * depth - (distance > hold ? across * (hold / distance) : across);
            const float weightA = (1.0f - contact.along) * work.free[a];
            const float weightB = contact.along * work.free[b];
            const float total = (1.0f - contact.along) * weightA + contact.along * weightB;
            if (total <= 0.0f) {
                continue;
            }
            positions[a] += move * (weightA / total);
            if (b != a) {
                positions[b] += move * (weightB / total);
            }
        }
    }

    // What is inside of something when a step begins (it was put there, or a block was placed on it) moves
    // out without getting any speed from it. In a substep even a millimeter would throw it out.
    void SoftBodies::leave(Work& work, float dt) {
        std::vector<glm::vec3>& positions = work.soft->positions;
        std::vector<glm::vec3>& moves = work.start; // Of use later on
        std::fill(moves.begin(), moves.end(), glm::vec3(0.0f));
        const auto last = [](const Contact& contact) {
            return contact.particle + (contact.along > 0.0f ? 1u : 0u);
        };
        const auto depth = [&](const Contact& contact) {
            const glm::vec3 position =
                glm::mix(positions[contact.particle], positions[last(contact)], contact.along);
            return contact.offset - glm::dot(contact.normal, position);
        };
        // Several contacts of a particle ask for the same: the farthest counts
        for (const Contact& contact : work.contacts) {
            const float wanted = std::min(depth(contact), kLeaveSpeed * dt);
            for (std::uint32_t i = contact.particle; i <= last(contact); ++i) {
                const float missing = wanted - glm::dot(contact.normal, moves[i]);
                if (wanted > 0.0f && missing > 0.0f) {
                    moves[i] += contact.normal * missing;
                }
            }
        }
        for (std::size_t i = 0; i < positions.size(); ++i) {
            positions[i] += moves[i] * work.free[i];
        }
        for (Contact& contact : work.contacts) {
            contact.offset -= std::max(depth(contact), 0.0f); // The rest, in the next steps
        }
    }

    void SoftBodies::solve(Work& work, const PhysicsSettings& settings, float dt) {
        SoftBody& soft = *work.soft;
        const std::size_t count = soft.positions.size();
        const auto columns = static_cast<std::size_t>(soft.columns);
        const auto rows = static_cast<std::size_t>(soft.rows);
        const int substeps = std::max(settings.softSubsteps, 1);
        const float share = 1.0f / static_cast<float>(substeps);
        const float h = dt * share;
        const float particleMass = std::max(soft.mass, 1e-6f) / static_cast<float>(count);
        const float soften = particleMass / (h * h); // From m/N to what the equations take

        const bool cloth = rows > 1;
        // Something always gives a little. For a rope with its ends pinned too far apart there would be no
        // solution. In a cloth the rows, the columns and the diagonals want different things: without this,
        // one that hangs from its corners would shake.
        const float slack = cloth ? 0.02f : 1e-4f;
        const float stretch = std::max(soft.stretch, 0.0f) * soften;
        const float stretchX = std::max(stretch * soft.spacing.x / (cloth ? soft.spacing.y : 1.0f), slack);
        const float stretchY = std::max(stretch * soft.spacing.y / soft.spacing.x, slack);
        const float diagonal = glm::length(soft.spacing);
        const float shear = std::max(soft.shear, 0.0f) * soften;
        const auto cube = [](float x) { return x * x * x; };
        const float stiffX = soft.stiffness * (cloth ? soft.spacing.y : 1.0f) / cube(soft.spacing.x);
        const float stiffY = soft.stiffness * soft.spacing.x / cube(soft.spacing.y);

        soft.previousPositions = soft.positions;
        blow(work, settings.wind, dt);
        work.start.resize(count);
        leave(work, dt);
        work.walls.assign(count, glm::vec3(0.0f));
        const bool fresh = soft.loads.size() != count;
        soft.loads.resize(count);
        work.loads.assign(soft.loads.begin(), soft.loads.end());
        const glm::vec3 gravity = settings.gravity * soft.gravityScale;
        const float keep = std::exp(-std::max(soft.damping, 0.0f) * h);

        const auto brace = [&](std::size_t a, std::size_t b) {
            const glm::vec3 link = soft.positions[b] - soft.positions[a];
            const float now = glm::length(link);
            const float weight = work.free[a] + work.free[b];
            if (now > 1e-9f && weight > 0.0f) {
                const glm::vec3 pull = link * ((now - diagonal) / (now * (weight + shear)));
                soft.positions[a] += pull * work.free[a];
                soft.positions[b] -= pull * work.free[b];
            }
        };

        for (int substep = 1; substep <= substeps; ++substep) {
            const float time = static_cast<float>(substep) * share;
            for (std::size_t i = 0; i < count; ++i) {
                work.start[i] = soft.positions[i];
                if (work.free[i] > 0.0f) {
                    // The tighter a string the faster it vibrates, up to more than these steps can follow.
                    // Where there is that much pull on them (its mean, over some 50 substeps) the particles
                    // get more inertia, but not more weight.
                    soft.loads[i] += (work.loads[i] - soft.loads[i]) * (fresh && substep == 2 ? 1.0f : 0.02f);
                    work.free[i] = std::min(kHighestLoad / std::max(soft.loads[i], kHighestLoad), 1.0f);
                    soft.velocities[i] =
                        (soft.velocities[i] + (gravity + work.pushes[i]) * (h * work.free[i])) * keep;
                    soft.positions[i] += soft.velocities[i] * h;
                } else {
                    soft.positions[i] = substep == substeps
                                            ? work.goals[i]
                                            : glm::mix(soft.previousPositions[i], work.goals[i], time);
                }
            }

            if (stiffX > 0.0f) {
                for (std::size_t row = 0; row < rows; ++row) {
                    solveBending(work, row * columns, 1, columns, std::max(soften / stiffX, 1e-5f));
                }
                for (std::size_t column = 0; column < columns && cloth; ++column) {
                    solveBending(work, column, columns, rows, std::max(soften / stiffY, 1e-5f));
                }
            }
            for (std::size_t row = 0; row + 1 < rows; ++row) {
                for (std::size_t i = row * columns; i + 1 < (row + 1) * columns; ++i) {
                    brace(i, i + columns + 1);
                    brace(i + 1, i + columns);
                }
            }
            std::fill(work.walls.begin(), work.walls.end(), glm::vec3(0.0f));
            solveContacts(work, time, share);
            std::fill(work.loads.begin(), work.loads.end(), 0.0f);
            for (std::size_t column = 0; column < columns && cloth; ++column) {
                solveChain(work, column, columns, rows, soft.spacing.y, stretchY);
            }
            for (std::size_t row = 0; row < rows; ++row) {
                solveChain(work, row * columns, 1, columns, soft.spacing.x, stretchX);
            }
            solveContacts(work, time, share);

            for (std::size_t i = 0; i < count; ++i) {
                glm::vec3 velocity = (soft.positions[i] - work.start[i]) / h;
                const float speed = glm::length(velocity);
                soft.velocities[i] = speed > kMaxSpeed ? velocity * (kMaxSpeed / speed) : velocity;
            }
            // Threads rub against each other: neighbors go along
            const float rubbing = std::min(kClothRubbing * h, 0.2f);
            for (std::size_t i = 0; i < count && cloth; ++i) {
                const auto drag = [&](std::size_t other) {
                    const glm::vec3 change = (soft.velocities[other] - soft.velocities[i]) * rubbing;
                    soft.velocities[i] += change;
                    soft.velocities[other] -= change;
                };
                if ((i + 1) % columns != 0) {
                    drag(i + 1);
                }
                if (i + columns < count) {
                    drag(i + columns);
                }
            }
        }
        rest(soft, work, settings, dt);
    }

    void SoftBodies::rest(SoftBody& soft, const Work& work, const PhysicsSettings& settings, float dt) {
        const float slow = settings.sleepVelocity * dt;
        float farthest = 0.0f;
        for (std::size_t i = 0; i < soft.positions.size(); ++i) {
            const glm::vec3 move = soft.positions[i] - soft.previousPositions[i];
            farthest = std::max(farthest, glm::dot(move, move));
        }
        if (work.checking) {
            soft.skippedSteps = 0;
            if (farthest > slow * slow) {
                soft.wake();
                return;
            }
        } else {
            soft.restTime = farthest > slow * slow ? 0.0f : soft.restTime + dt;
            if (!soft.canSleep || settings.sleepVelocity <= 0.0f || soft.restTime < settings.sleepDelay) {
                return;
            }
            soft.sleeping = true;
            soft.skippedSteps = 0;
        }
        // As it was, or it would creep with each check
        if (work.checking) {
            soft.positions = soft.previousPositions;
        }
        std::fill(soft.velocities.begin(), soft.velocities.end(), glm::vec3(0.0f));
    }

    void SoftBodies::step(Registry& registry, const std::vector<PhysicsWorld::BodyEntry>& bodies,
                          const PhysicsSettings& settings, const SolidQuery& voxels, float dt,
                          JobSystem* jobs) {
        findObstacles(registry, bodies, dt);
        m_workCount = 0;
        std::size_t particles = 0;
        registry.each<SoftBody>([&](Entity, SoftBody& soft) {
            if (!soft.valid()) {
                return;
            }
            if (m_work.size() == m_workCount) {
                m_work.emplace_back();
            }
            Work& work = m_work[m_workCount];
            work.soft = &soft;
            if (prepare(registry, work, settings)) {
                findContacts(work, settings, voxels, dt);
                particles += soft.positions.size();
                ++m_workCount;
            }
        });
        // They don't touch each other, so the order doesn't matter
        constexpr std::size_t kWorthSharing = 256;
        parallelFor(m_workCount > 1 && particles >= kWorthSharing ? jobs : nullptr, m_workCount, 1,
                    [&](std::size_t first, std::size_t last) {
                        for (std::size_t i = first; i < last; ++i) {
                            solve(m_work[i], settings, dt);
                        }
                    });
    }

} // namespace mge
