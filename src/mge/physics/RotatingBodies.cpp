#include <mge/physics/RotatingBodies.h>

#include <mge/physics/Joints.h>
#include <mge/physics/MeshCollider.h>
#include <mge/physics/VoxelCollision.h>

#include <algorithm>
#include <cmath>
#include <optional>

namespace mge {

    namespace {

        // Shapes closer than this have a contact, so that resting ones keep it (m)
        constexpr float kSpeculativeDistance = 0.02f;
        // Minimum approach speed to bounce (m/s), as for bodies that don't rotate
        constexpr float kRestitutionThreshold = 0.5f;
        // Overlapping shapes are pushed apart at most this fast (m/s)
        constexpr float kMaxPushSpeed = 3.0f;
        // Stiffness of the contacts (Hz) and damping (1 = critical)
        constexpr float kContactFrequency = 30.0f;
        constexpr float kContactDamping = 10.0f;
        // Bodies that touch something and are slower than this many times sleepVelocity lose their spin
        // faster the slower they are, up to this much (1/s), like when rolling in reality. Without it a ball
        // twirls in place for a minute and a capsule rolls back and forth in a hollow for ever, and they keep
        // awake everything that touches them.
        constexpr float kSettlingSpeed = 40.0f;
        constexpr float kRollingDamping = 2.0f;
        constexpr float kRockingDamping = 8.0f; // Back and forth, or in place
        // A contact is the one of the last step if it moved less than this on one of the bodies (m)
        constexpr float kSamePoint = 0.03f;
        constexpr float kSameNormal = 0.95f;
        // Bodies whose bounds take more cells than this don't go into the hash
        constexpr float kMaxHashCells = 64.0f;
        // With more blocks than this around a very fast or huge body, only those that touch it now count
        constexpr float kMaxBlocks = 32768.0f;
        // Turn per substep that the integration can follow (rad)
        constexpr float kMaxTurn = 0.7f;
        constexpr float kGroundNormal = 0.7f;
        // Round bodies that pass each other faster than this for their size aren't rolling
        constexpr float kMaxNormalSlope = 0.3f;

        bool precedes(Entity a, Entity b) {
            return a.index != b.index ? a.index < b.index : a.generation < b.generation;
        }

        glm::vec3 anyPerpendicular(const glm::vec3& n) {
            const glm::vec3 other =
                std::abs(n.x) < 0.57f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            return glm::normalize(glm::cross(n, other));
        }

        glm::mat3 skew(const glm::vec3& v) {
            return glm::mat3(0.0f, v.z, -v.y, -v.z, 0.0f, v.x, v.y, -v.x, 0.0f);
        }

        // Distance from the center to the nearest point of the surface
        float innerRadius(const RigidBody& body) {
            if (body.shape == ShapeType::Box) {
                return std::min({body.halfExtents.x, body.halfExtents.y, body.halfExtents.z});
            }
            return body.radius;
        }

        // Distance from the center to the farthest one
        float outerRadius(const RigidBody& body) {
            switch (body.shape) {
            case ShapeType::Box: return glm::length(body.halfExtents);
            case ShapeType::Capsule: return std::max(body.height * 0.5f, body.radius);
            default: return body.radius;
            }
        }

        // How much closer a point of the body can get to something in this step
        float reach(const RigidBody& body, float dt) {
            float speed = glm::length(body.velocity);
            if (body.rotates && body.shape != ShapeType::Sphere && body.shape != ShapeType::Mesh) {
                speed += glm::length(body.angularVelocity) * (outerRadius(body) - innerRadius(body));
            }
            return speed * dt;
        }

        // Box around the body and where it goes in this step
        Aabb sweptBounds(const RigidBody& body, const Transform& transform, float dt) {
            const glm::vec3& position = transform.position;
            Aabb box = body.oriented() ? body.bounds(position, transform.rotation) : body.bounds(position);
            const glm::vec3 motion = body.velocity * dt;
            const float slack = kSpeculativeDistance + reach(body, dt) - glm::length(motion);
            box.min += glm::min(motion, glm::vec3(0.0f)) - slack;
            box.max += glm::max(motion, glm::vec3(0.0f)) + slack;
            return box;
        }

        bool isStill(const RigidBody& body) {
            return body.velocity == glm::vec3(0.0f) && body.angularVelocity == glm::vec3(0.0f);
        }

        template <typename Entry> bool isFixed(const Entry& entry) {
            return entry.asleep || entry.body->inverseMass() <= 0.0f;
        }

        template <typename Entry> PlacedShape placed(const Entry& entry) {
            return PlacedShape::of(*entry.body, entry.transform->position,
                                   glm::normalize(entry.transform->rotation));
        }

    } // namespace

    void RotatingBodies::step(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                              const SolidQuery& voxels, float dt, Joints* joints) {
        // Room for the case in which all of them sleep, so that it isn't allocated little by little
        m_sleeping.reserve(bodies.capacity());
        m_awake.reserve(bodies.capacity());
        m_awakeIndices.reserve(bodies.capacity());
        // As well for what many bodies in a heap need, though those of one step rarely do
        m_nearFixed.reserve(2 * bodies.capacity());
        m_pairs.reserve(4 * bodies.capacity());
        m_contacts.reserve(4 * bodies.capacity());
        m_found.reserve(64);
        m_points.reserve(16);
        m_remembered.reserve(m_contacts.capacity());
        m_newlyRemembered.reserve(m_contacts.capacity());
        m_asleepContacts.reserve(m_contacts.capacity());

        m_sleeping.update(bodies, settings, voxels);
        if (m_sleeping.size() > 0) {
            touchSleeping(bodies, settings, dt);
        }
        recallWoken();
        if (m_sleeping.size() == 0) {
            solveAll(bodies, settings, voxels, dt, joints);
            return;
        }

        // The sleeping ones don't take part, except those that hold up something that doesn't sleep
        m_awake.clear();
        m_awakeIndices.clear();
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            if (!bodies[i].asleep || bodies[i].solved) {
                m_awake.push_back(bodies[i]);
                m_awakeIndices.push_back(i);
            }
        }
        solveAll(m_awake, settings, voxels, dt, joints);
        for (std::size_t i = 0; i < m_awake.size(); ++i) {
            bodies[m_awakeIndices[i]] = m_awake[i];
        }
    }

    void RotatingBodies::solveAll(std::vector<PhysicsWorld::BodyEntry>& bodies,
                                  const PhysicsSettings& settings, const SolidQuery& voxels, float dt,
                                  Joints* joints) {
        findPairs(bodies, settings, voxels, dt);
        if (joints) {
            joints->separate(bodies, m_pairs);
        }
        prepareBodies(bodies, settings);
        findContacts(bodies, voxels, dt);
        const int substeps = std::max(settings.substeps, 1);
        const float h = dt / static_cast<float>(substeps);
        prepareContacts(h);
        if (joints) {
            joints->prepare(bodies, m_moving, h);
        }
        for (int i = 0; i < substeps; ++i) {
            integrateVelocities(h);
            if (joints) {
                joints->warmStart(m_moving);
            }
            warmStart();
            if (joints) {
                joints->solve(m_moving, true);
            }
            solve(h, true);
            integratePositions(h);
            if (joints) {
                joints->solve(m_moving, false);
                joints->measure();
            }
            solve(h, false);
        }
        bounce();
        if (joints) {
            joints->finish(m_moving, substeps);
        }

        finish(bodies, settings, voxels, dt);
        fallAsleep(bodies, settings, voxels, dt, joints);
        remember(bodies);
    }

    void RotatingBodies::touchSleeping(std::vector<PhysicsWorld::BodyEntry>& bodies,
                                       const PhysicsSettings& settings, float dt) {
        for (const PhysicsWorld::BodyEntry& entry : bodies) {
            if (entry.asleep) {
                continue;
            }
            const RigidBody& body = *entry.body;
            bool disturbs = true;
            if (isFixed(entry)) {
                if (!entry.moved && isStill(body)) {
                    continue; // As when they fell asleep
                }
            } else if (!body.oriented()) {
                disturbs = glm::length(body.velocity) >= settings.sleepVelocity;
            }
            m_sleeping.query(sweptBounds(body, *entry.transform, dt), m_found);
            for (const std::uint32_t i : m_found) {
                collide(entry, bodies[i], dt);
                if (m_points.empty()) {
                    continue;
                }
                if (disturbs) {
                    m_sleeping.mark(bodies[i]);
                } else {
                    bodies[i].solved = true;
                }
            }
        }
        m_sleeping.wakeMarked(bodies);
    }

    void RotatingBodies::recallWoken() {
        const auto first = std::partition(m_asleepContacts.begin(), m_asleepContacts.end(),
                                          [&](const Remembered& r) { return !m_sleeping.wokeUp(r.island); });
        m_sleeping.clearWoken();
        if (first == m_asleepContacts.end()) {
            return;
        }
        m_remembered.insert(m_remembered.end(), first, m_asleepContacts.end());
        m_asleepContacts.erase(first, m_asleepContacts.end());
        std::sort(m_remembered.begin(), m_remembered.end(), [](const Remembered& x, const Remembered& y) {
            if (x.a != y.a) {
                return precedes(x.a, y.a);
            }
            // The voxels come after every body
            return x.b != y.b && x.b != kNullEntity && (y.b == kNullEntity || precedes(x.b, y.b));
        });
    }

    std::uint32_t RotatingBodies::rootOf(std::uint32_t body) {
        while (m_islands[body].parent != body) {
            m_islands[body].parent = m_islands[m_islands[body].parent].parent;
            body = m_islands[body].parent;
        }
        return body;
    }

    void RotatingBodies::fallAsleep(std::vector<PhysicsWorld::BodyEntry>& bodies,
                                    const PhysicsSettings& settings, const SolidQuery& voxels, float dt,
                                    const Joints* joints) {
        m_islands.assign(bodies.size() + 1, Island{});
        if (settings.sleepVelocity <= 0.0f) {
            return;
        }
        for (const Contact& contact : m_contacts) {
            if (contact.peakImpulse > 0.0f) {
                m_islands[contact.a].touching = m_islands[contact.b].touching = true;
            }
        }
        bool any = false;
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            Island& island = m_islands[i];
            RigidBody& body = *bodies[i].body;
            island.parent = i;
            island.member = body.oriented() && !isFixed(bodies[i]);
            if (island.member) {
                const float size = outerRadius(body);
                const float speed = glm::length(body.velocity) + glm::length(body.angularVelocity) * size;
                // At rest is staying in a place, rather than being slow: one that lies across others may rock
                // on them for ever. The place is dragged along by what goes too far from it.
                const Transform& transform = *bodies[i].transform;
                const float turned = 2.0f * glm::length(transform.rotation - body.restRotation);
                const float strayed = glm::length(transform.position - body.restPosition) + turned * size;
                const float dragged = strayed - settings.sleepVelocity * settings.sleepDelay;
                if (dragged > 0.0f) {
                    const float part = dragged / strayed;
                    body.restPosition = glm::mix(body.restPosition, transform.position, part);
                    body.restRotation =
                        glm::normalize(body.restRotation * (1.0f - part) + transform.rotation * part);
                }
                const float slowness = 1.0f - speed / (kSettlingSpeed * settings.sleepVelocity);
                if (island.touching && body.canSleep && slowness > 0.0f) {
                    const float damping = dragged > 0.0f ? kRollingDamping : kRockingDamping;
                    body.angularVelocity /= 1.0f + dt * damping * slowness;
                }
                const bool leaves = dragged > settings.sleepVelocity * dt;
                body.restTime = leaves ? 0.0f : body.restTime + dt;
                island.restless = !body.canSleep || body.restTime < settings.sleepDelay;
                any = any || !island.restless;
            } else if (isFixed(bodies[i])) {
                island.restless = !isStill(body);
            } else {
                // Without this step's gravity, which its velocity has until it moves
                island.restless = glm::length(m_moving[i].velocity) >= settings.sleepVelocity;
            }
        }
        if (!any) {
            return;
        }

        if (joints) {
            // What hangs from a body that never sleeps doesn't either
            const auto neverSleeps = [&](std::uint32_t i) {
                return i < bodies.size() && !m_islands[i].member && !isFixed(bodies[i]);
            };
            for (const Joints::Link& link : joints->links()) {
                if (link.turning || neverSleeps(link.a) || neverSleeps(link.b)) {
                    for (const std::uint32_t i : {link.a, link.b}) {
                        m_islands[i].restless = m_islands[i].restless || m_islands[i].member;
                    }
                }
            }
        }
        const auto connect = [&](std::uint32_t a, std::uint32_t b, bool holds) {
            const bool both = m_islands[a].member && m_islands[b].member;
            const std::uint32_t member = m_islands[a].member ? a : b;
            if (!m_islands[member].member) {
                return;
            }
            Island& root = m_islands[rootOf(member)];
            Island& other = m_islands[both ? rootOf(b) : member == a ? b : a];
            root.restless = root.restless || other.restless;
            if (both) {
                root.supported = root.supported || other.supported;
                other.parent = root.parent;
            } else {
                root.supported = root.supported || holds;
            }
        };
        for (const Contact& contact : m_contacts) {
            connect(contact.a, contact.b, contact.peakImpulse > 0.0f);
        }
        if (joints) {
            for (const Joints::Link& link : joints->links()) {
                connect(link.a, link.b, true);
            }
        }

        any = false;
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            if (!m_islands[i].member) {
                continue;
            }
            Island& root = m_islands[rootOf(i)];
            if (root.restless || !root.supported) {
                continue;
            }
            if (root.id == 0) {
                root.id = m_sleeping.newIsland();
            }
            m_islands[i].id = root.id;
            m_sleeping.add(bodies[i], root.id, voxels);
            any = true;
        }
        if (!any) {
            return;
        }
        const auto support = [&](std::uint32_t indexA, std::uint32_t indexB) {
            const Island& a = m_islands[indexA];
            const Island& b = m_islands[indexB];
            if (a.id != 0 && !b.member && indexB < bodies.size()) {
                m_sleeping.addSupport(bodies[indexB], a.id);
            } else if (b.id != 0 && !a.member) {
                m_sleeping.addSupport(bodies[indexA], b.id);
            }
        };
        for (const Contact& contact : m_contacts) {
            support(contact.a, contact.b);
        }
        if (joints) {
            for (const Joints::Link& link : joints->links()) {
                support(link.a, link.b);
            }
        }
        m_sleeping.end();
    }

    void RotatingBodies::findPairs(const std::vector<PhysicsWorld::BodyEntry>& bodies,
                                   const PhysicsSettings& settings, const SolidQuery& voxels, float dt) {
        if (m_hash.cellSize() != settings.cellSize) {
            m_hash = SpatialHash(settings.cellSize);
        }
        m_hash.clear();
        m_large.clear();
        m_bounds.clear();
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            m_bounds.push_back(sweptBounds(*bodies[i].body, *bodies[i].transform, dt));
            if (!bodies[i].body->oriented()) {
                continue;
            }
            const glm::vec3 cells = m_bounds[i].size() / settings.cellSize + 1.0f;
            if (cells.x * cells.y * cells.z > kMaxHashCells) {
                m_large.push_back(i);
            } else {
                m_hash.insert(i, m_bounds[i]);
            }
        }

        m_hash.computePairs(m_pairs);
        const auto add = [&](std::uint32_t i, std::uint32_t j) {
            m_pairs.emplace_back(std::min(i, j), std::max(i, j));
        };
        for (std::size_t n = 0; n < m_large.size(); ++n) {
            const std::uint32_t large = m_large[n];
            for (std::uint32_t i = 0; i < bodies.size(); ++i) {
                // A pair of large ones once
                const bool counted = i <= large && std::binary_search(m_large.begin(), m_large.end(), i);
                if (!counted && m_bounds[i].intersects(m_bounds[large])) {
                    add(i, large);
                }
            }
        }
        if (m_hash.size() > 0) {
            for (std::uint32_t i = 0; i < bodies.size(); ++i) {
                if (!bodies[i].body->oriented()) {
                    m_hash.query(m_bounds[i], m_found);
                    for (const std::uint32_t other : m_found) {
                        add(i, other);
                    }
                }
            }
        }
        m_pairs.erase(std::remove_if(m_pairs.begin(), m_pairs.end(),
                                     [&](const auto& pair) {
                                         return isFixed(bodies[pair.first]) && isFixed(bodies[pair.second]);
                                     }),
                      m_pairs.end());
        if (voxels) {
            for (std::uint32_t i = 0; i < bodies.size(); ++i) {
                if (bodies[i].body->oriented() && !isFixed(bodies[i])) {
                    m_pairs.emplace_back(i, kVoxels);
                }
            }
        }
        std::sort(m_pairs.begin(), m_pairs.end());
    }

    void RotatingBodies::prepareBodies(const std::vector<PhysicsWorld::BodyEntry>& bodies,
                                       const PhysicsSettings& settings) {
        m_moving.assign(bodies.size() + 1, Moving{});
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            const RigidBody& body = *bodies[i].body;
            Moving& moving = m_moving[i];
            moving.velocity = body.velocity;
            moving.inverseMass = isFixed(bodies[i]) ? 0.0f : body.inverseMass();
            moving.linearDamping = body.linearDamping;
            if (body.oriented()) {
                moving.rotation = glm::normalize(bodies[i].transform->rotation);
            }
            moving.coreRadius = innerRadius(body) * 0.5f;
            if (body.rotates && !bodies[i].asleep) {
                moving.turns = true;
                moving.angularVelocity = body.angularVelocity;
                moving.angularDamping = body.angularDamping;
                moving.inertia = body.inertia();
                moving.inverseInertia = body.inverseInertia(moving.rotation);
                const auto [low, high] = std::minmax({moving.inertia.x, moving.inertia.y, moving.inertia.z});
                moving.gyroscopic = high - low > 1e-3f * high;
            }
            moving.onGround = moving.inverseMass > 0.0f && !body.oriented() && body.grounded;
            if (moving.inverseMass > 0.0f) {
                moving.acceleration = settings.gravity * body.gravityScale + body.force * moving.inverseMass;
                moving.torque = body.torque;
            }
        }
    }

    void RotatingBodies::collide(const PhysicsWorld::BodyEntry& a, const PhysicsWorld::BodyEntry& b,
                                 float dt) {
        const PlacedShape shapeA = placed(a);
        const PlacedShape shapeB = placed(b);
        const float margin = kSpeculativeDistance + reach(*a.body, dt) + reach(*b.body, dt);
        const glm::vec3 velocity = b.body->velocity - a.body->velocity;
        m_points.clear();
        if (shapeB.type == ShapeType::Mesh) {
            collideShapes(shapeB, shapeA, -velocity, margin, m_points, m_scratch);
            for (ContactPoint& point : m_points) {
                point.normal = -point.normal;
            }
        } else {
            collideShapes(shapeA, shapeB, velocity, margin, m_points, m_scratch);
        }
        if (shapeA.radius <= 0.0f || shapeB.radius <= 0.0f) {
            return;
        }
        // Between round shapes the normal turns as one rolls over the other. With the one of the middle of
        // the step, rather than of its start, that doesn't add energy: a capsule in a hollow comes to rest.
        const auto velocityAt = [](const PhysicsWorld::BodyEntry& entry, const glm::vec3& place) {
            return entry.body->velocity +
                   glm::cross(entry.body->angularVelocity, place - entry.transform->position);
        };
        for (ContactPoint& point : m_points) {
            const float gap = point.separation * 0.5f;
            const glm::vec3 coreA = point.position - point.normal * (shapeA.radius + gap);
            const glm::vec3 coreB = point.position + point.normal * (shapeB.radius + gap);
            const glm::vec3 between = velocityAt(b, coreB) - velocityAt(a, coreA);
            const glm::vec3 slide = (between - point.normal * glm::dot(between, point.normal)) * (0.5f * dt);
            const float distance = shapeA.radius + shapeB.radius + point.separation;
            if (glm::length(slide) < kMaxNormalSlope * distance) {
                point.normal = glm::normalize(point.normal * distance + slide);
                point.position = coreA + point.normal * (shapeA.radius + gap);
            }
        }
    }

    void RotatingBodies::findContacts(std::vector<PhysicsWorld::BodyEntry>& bodies, const SolidQuery& voxels,
                                      float dt) {
        m_contacts.clear();
        m_nearFixed.clear();
        m_nextRemembered = 0;
        for (const auto& [a, b] : m_pairs) {
            PhysicsWorld::BodyEntry& entryA = bodies[a];
            if (b == kVoxels) {
                const PlacedShape shape = placed(entryA);
                m_points.clear();
                const float margin = kSpeculativeDistance + reach(*entryA.body, dt);
                Aabb region = m_bounds[a];
                const glm::vec3 blocks = region.size() + 3.0f;
                const bool tooFar = blocks.x * blocks.y * blocks.z > kMaxBlocks;
                if (tooFar) {
                    region = entryA.body->bounds(entryA.transform->position, m_moving[a].rotation);
                }
                m_moving[a].nearVoxels = collideBlocks(voxels, region, shape, entryA.body->velocity, margin,
                                                       m_points, m_scratch) ||
                                         tooFar;
                for (ContactPoint& point : m_points) {
                    point.normal = -point.normal; // The body is A
                }
            } else {
                PhysicsWorld::BodyEntry& entryB = bodies[b];
                collide(entryA, entryB, dt);
                if (isFixed(entryB)) {
                    m_nearFixed.emplace_back(a, b);
                } else if (isFixed(entryA)) {
                    m_nearFixed.emplace_back(b, a);
                }
                if (!m_points.empty()) {
                    entryA.solved = true;
                    entryB.solved = true;
                }
            }
            if (!m_points.empty()) {
                addContacts(bodies, a, b);
            }
        }
    }

    void RotatingBodies::addContacts(const std::vector<PhysicsWorld::BodyEntry>& bodies, std::uint32_t a,
                                     std::uint32_t b) {
        const std::size_t firstContact = m_contacts.size();
        const RigidBody& bodyA = *bodies[a].body;
        const bool againstVoxels = b == kVoxels;
        const RigidBody* bodyB = againstVoxels ? nullptr : bodies[b].body;
        const std::uint32_t indexB = againstVoxels ? static_cast<std::uint32_t>(bodies.size()) : b;
        const glm::vec3 centerB = againstVoxels ? glm::vec3(0.0f) : bodies[b].transform->position;

        for (const ContactPoint& point : m_points) {
            Contact contact;
            contact.a = a;
            contact.b = indexB;
            contact.normal.axis = point.normal;
            contact.tangent.axis = anyPerpendicular(point.normal);
            contact.bitangent.axis = glm::cross(point.normal, contact.tangent.axis);
            contact.offsetA = point.position - bodies[a].transform->position;
            contact.offsetB = point.position - centerB;
            contact.separation = point.separation;
            contact.friction = bodyB ? std::sqrt(bodyA.friction * bodyB->friction) : bodyA.friction;
            contact.restitution = bodyB ? std::min(bodyA.restitution, bodyB->restitution) : bodyA.restitution;

            m_contacts.push_back(contact);
        }
        recall(firstContact, bodies[a].entity, againstVoxels ? kNullEntity : bodies[b].entity);
    }

    void RotatingBodies::prepareContacts(float h) {
        // A body that doesn't rotate and rests on the ground carries what is on top of it as if it was part
        // of the ground: it has no contacts of its own to pass the weight on, and the caller adds its
        // gravity. Not one that rests on a body that rotates.
        for (const Contact& contact : m_contacts) {
            if (contact.normal.axis.y > kGroundNormal) {
                m_moving[contact.b].onGround = false;
            } else if (contact.normal.axis.y < -kGroundNormal) {
                m_moving[contact.a].onGround = false;
            }
        }
        for (Moving& body : m_moving) {
            if (body.onGround) {
                body.acceleration = glm::vec3(0.0f);
            }
        }

        for (Contact& contact : m_contacts) {
            const Moving& a = m_moving[contact.a];
            const Moving& b = m_moving[contact.b];
            contact.inverseMassA = a.onGround && contact.normal.axis.y > kGroundNormal ? 0.0f : a.inverseMass;
            contact.inverseMassB =
                b.onGround && contact.normal.axis.y < -kGroundNormal ? 0.0f : b.inverseMass;
            contact.fixedSide = contact.inverseMassA <= 0.0f || contact.inverseMassB <= 0.0f;

            for (Row* row : {&contact.normal, &contact.tangent, &contact.bitangent}) {
                row->turnA = glm::cross(contact.offsetA, row->axis);
                row->turnB = glm::cross(contact.offsetB, row->axis);
                row->spinA = a.inverseInertia * row->turnA;
                row->spinB = b.inverseInertia * row->turnB;
                const float inverse = contact.inverseMassA + contact.inverseMassB +
                                      glm::dot(row->turnA, row->spinA) + glm::dot(row->turnB, row->spinB);
                row->mass = inverse > 0.0f ? 1.0f / inverse : 0.0f;
            }
            contact.approach = relativeVelocity(contact, contact.normal);
        }

        // The points between two bodies that push the same way share the stiffness: each on its own would
        // take the whole weight, and for a tall box, whose corners turn it little, four of them add up to
        // three times too much, which keeps it trembling for ever.
        const float frequency = std::min(kContactFrequency, 0.25f / h);
        for (std::size_t first = 0, last = 0; first < m_contacts.size(); first = last) {
            const Contact& pair = m_contacts[first];
            while (last < m_contacts.size() && m_contacts[last].a == pair.a && m_contacts[last].b == pair.b) {
                ++last;
            }
            const float inverseMass = pair.inverseMassA + pair.inverseMassB;
            const float shared = pair.fixedSide ? 2.0f * frequency : frequency;
            for (std::size_t i = first; i < last; ++i) {
                float mass = 0.0f;
                for (std::size_t j = first; j < last; ++j) {
                    const float along =
                        std::max(glm::dot(m_contacts[i].normal.axis, m_contacts[j].normal.axis), 0.0f);
                    mass += along * along * m_contacts[j].normal.mass;
                }
                // 1 for a cube. What there is above that counts more: found by trying boxes of many sizes.
                const float excess = std::max(mass * inverseMass - 1.0f, 0.0f);
                m_contacts[i].soft = Softness::of(shared / (1.0f + 1.5f * excess), kContactDamping, h);
            }
        }
    }

    void RotatingBodies::recall(std::size_t firstContact, Entity a, Entity b) {
        // Both lists are in the order of the pairs, with the voxels after every body
        const auto before = [&](const Remembered& r) {
            if (r.a != a) {
                return precedes(r.a, a);
            }
            if (r.b == b || r.b == kNullEntity) {
                return false;
            }
            return b == kNullEntity || precedes(r.b, b);
        };
        while (m_nextRemembered < m_remembered.size() && before(m_remembered[m_nextRemembered])) {
            ++m_nextRemembered;
        }
        std::size_t end = m_nextRemembered;
        while (end < m_remembered.size() && m_remembered[end].a == a && m_remembered[end].b == b) {
            ++end;
        }
        if (end == m_nextRemembered) {
            return;
        }

        const bool onlyOne = end - m_nextRemembered == 1 && m_contacts.size() - firstContact == 1;
        for (std::size_t i = firstContact; i < m_contacts.size(); ++i) {
            Contact& contact = m_contacts[i];
            const glm::vec3 localA = glm::conjugate(m_moving[contact.a].rotation) * contact.offsetA;
            const glm::vec3 localB = glm::conjugate(m_moving[contact.b].rotation) * contact.offsetB;
            Remembered* same = nullptr;
            float nearest = kSamePoint * kSamePoint;
            for (std::size_t k = m_nextRemembered; k < end; ++k) {
                Remembered& old = m_remembered[k];
                if (glm::dot(old.normal, contact.normal.axis) < kSameNormal || old.normalImpulse <= 0.0f) {
                    continue;
                }
                const glm::vec3 da = old.localA - localA;
                const glm::vec3 db = old.localB - localB;
                const float distanceSq = std::min(glm::dot(da, da), glm::dot(db, db));
                if (onlyOne || distanceSq < nearest) {
                    nearest = distanceSq;
                    same = &old;
                }
            }
            if (same) {
                contact.normal.impulse = same->normalImpulse;
                contact.tangent.impulse = glm::dot(same->friction, contact.tangent.axis);
                contact.bitangent.impulse = glm::dot(same->friction, contact.bitangent.axis);
                same->normalImpulse = 0.0f; // Used
            }
        }
        m_nextRemembered = end;
    }

    float RotatingBodies::relativeVelocity(const Contact& contact, const Row& row) const {
        const Moving& a = m_moving[contact.a];
        const Moving& b = m_moving[contact.b];
        return glm::dot(row.axis, b.velocity - a.velocity) + glm::dot(row.turnB, b.angularVelocity) -
               glm::dot(row.turnA, a.angularVelocity);
    }

    void RotatingBodies::apply(const Contact& contact, const Row& row, float impulse) {
        Moving& a = m_moving[contact.a];
        Moving& b = m_moving[contact.b];
        a.velocity -= row.axis * (impulse * contact.inverseMassA);
        a.angularVelocity -= row.spinA * impulse;
        b.velocity += row.axis * (impulse * contact.inverseMassB);
        b.angularVelocity += row.spinB * impulse;
    }

    void RotatingBodies::integrateVelocities(float h) {
        for (Moving& body : m_moving) {
            if (body.inverseMass <= 0.0f) {
                continue;
            }
            body.velocity = (body.velocity + body.acceleration * h) / (1.0f + h * body.linearDamping);
            if (!body.turns) {
                continue;
            }
            if (body.torque != glm::vec3(0.0f)) {
                body.angularVelocity += body.inverseInertia * body.torque * h;
            }
            if (body.gyroscopic) {
                // A long body changes its axis as it tumbles. One Newton step of the implicit equation, which
                // never adds energy (Catto, GDC 2015).
                const glm::mat3 axes = glm::mat3_cast(body.rotation);
                const glm::vec3 w = body.angularVelocity * axes;
                const glm::vec3 momentum = body.inertia * w;
                const glm::mat3 inertia(body.inertia.x, 0.0f, 0.0f, 0.0f, body.inertia.y, 0.0f, 0.0f, 0.0f,
                                        body.inertia.z);
                const glm::mat3 jacobian = inertia + (skew(w) * inertia - skew(momentum)) * h;
                body.angularVelocity = axes * (w - glm::inverse(jacobian) * (glm::cross(w, momentum) * h));
            }
            body.angularVelocity /= 1.0f + h * body.angularDamping;
            const float turn = glm::length(body.angularVelocity) * h;
            if (turn > kMaxTurn) {
                body.angularVelocity *= kMaxTurn / turn;
            }
        }
    }

    void RotatingBodies::integratePositions(float h) {
        for (Moving& body : m_moving) {
            body.moved += body.velocity * h;
            if (body.turns) {
                const glm::quat spin(0.0f, body.angularVelocity * (0.5f * h));
                body.rotation = glm::normalize(body.rotation + spin * body.rotation);
                body.turned = glm::normalize(body.turned + spin * body.turned);
                body.drift = glm::mat3_cast(body.turned) - glm::mat3(1.0f);
            }
        }
    }

    void RotatingBodies::warmStart() {
        for (const Contact& contact : m_contacts) {
            for (const Row* row : {&contact.normal, &contact.tangent, &contact.bitangent}) {
                apply(contact, *row, row->impulse);
            }
        }
    }

    void RotatingBodies::solve(float h, bool pushOut) {
        for (Contact& contact : m_contacts) {
            Moving& a = m_moving[contact.a];
            Moving& b = m_moving[contact.b];
            Row& normal = contact.normal;
            // Copies, so that the compiler can keep them in registers: this is the innermost loop
            glm::vec3 velocityA = a.velocity;
            glm::vec3 velocityB = b.velocity;
            glm::vec3 spinA = a.angularVelocity;
            glm::vec3 spinB = b.angularVelocity;
            const auto approach = [&](const Row& row) {
                return glm::dot(row.axis, velocityB - velocityA) + glm::dot(row.turnB, spinB) -
                       glm::dot(row.turnA, spinA);
            };
            const auto push = [&](const Row& row, float impulse) {
                velocityA -= row.axis * (impulse * contact.inverseMassA);
                spinA -= row.spinA * impulse;
                velocityB += row.axis * (impulse * contact.inverseMassB);
                spinB += row.spinB * impulse;
            };

            const glm::vec3 shift = b.moved - a.moved + b.drift * contact.offsetB - a.drift * contact.offsetA;
            const float separation = contact.separation + glm::dot(shift, normal.axis);
            float bias = 0.0f;
            float massScale = 1.0f;
            float impulseScale = 0.0f;
            if (separation > 0.0f) {
                bias = separation / h; // May come closer, but not go through
            } else if (pushOut) {
                bias = std::max(contact.soft.biasRate * separation, -kMaxPushSpeed);
                massScale = contact.soft.massScale;
                impulseScale = contact.soft.impulseScale;
            }
            const float total = std::max(normal.impulse * (1.0f - impulseScale) -
                                             normal.mass * massScale * (approach(normal) + bias),
                                         0.0f);
            push(normal, total - normal.impulse);
            normal.impulse = total;
            contact.peakImpulse = std::max(contact.peakImpulse, total);

            // Both directions at once, inside a circle
            Row& tangent = contact.tangent;
            Row& bitangent = contact.bitangent;
            const float limit = contact.friction * total;
            float along = tangent.impulse - approach(tangent) * tangent.mass;
            float across = bitangent.impulse - approach(bitangent) * bitangent.mass;
            const float lengthSq = along * along + across * across;
            if (lengthSq > limit * limit) {
                const float scale = limit / std::sqrt(lengthSq);
                along *= scale;
                across *= scale;
            }
            push(tangent, along - tangent.impulse);
            push(bitangent, across - bitangent.impulse);
            tangent.impulse = along;
            bitangent.impulse = across;
            a.velocity = velocityA;
            b.velocity = velocityB;
            a.angularVelocity = spinA;
            b.angularVelocity = spinB;
        }
    }

    void RotatingBodies::bounce() {
        for (Contact& contact : m_contacts) {
            if (contact.restitution <= 0.0f || contact.approach > -kRestitutionThreshold ||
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

    void RotatingBodies::remember(const std::vector<PhysicsWorld::BodyEntry>& bodies) {
        m_newlyRemembered.clear();
        for (const Contact& contact : m_contacts) {
            const std::uint32_t island = std::max(m_islands[contact.a].id, m_islands[contact.b].id);
            if (contact.normal.impulse <= 0.0f) {
                continue;
            }
            // Where the point is on each body as it was found, before this step moved them
            const auto local = [&](std::uint32_t body, const glm::vec3& offset) {
                const Moving& moving = m_moving[body];
                return glm::conjugate(glm::conjugate(moving.turned) * moving.rotation) * offset;
            };
            std::vector<Remembered>& list = island != 0 ? m_asleepContacts : m_newlyRemembered;
            list.push_back(
                {bodies[contact.a].entity, contact.b < bodies.size() ? bodies[contact.b].entity : kNullEntity,
                 local(contact.a, contact.offsetA), local(contact.b, contact.offsetB), contact.normal.axis,
                 contact.tangent.axis * contact.tangent.impulse +
                     contact.bitangent.axis * contact.bitangent.impulse,
                 contact.normal.impulse, island});
        }
        std::swap(m_remembered, m_newlyRemembered);
    }

    void RotatingBodies::stopAtFixed(const std::vector<PhysicsWorld::BodyEntry>& bodies) {
        for (const auto& [index, fixed] : m_nearFixed) {
            Moving& body = m_moving[index];
            const glm::vec3 motion = body.moved - m_moving[fixed].moved;
            const float length = glm::length(motion);
            if (length <= body.coreRadius) {
                continue; // The contacts see it coming
            }
            const RigidBody& other = *bodies[fixed].body;
            const Transform& transform = *bodies[fixed].transform;
            const glm::quat toLocal =
                other.oriented() ? glm::conjugate(glm::normalize(transform.rotation)) : glm::quat(1, 0, 0, 0);
            const glm::vec3 from = toLocal * (bodies[index].transform->position - transform.position);
            const glm::vec3 delta = toLocal * motion;
            float part = 1.0f;
            if (other.shape == ShapeType::Mesh && other.mesh) {
                const ShapeCastHit hit =
                    other.mesh->sphereCast(Sphere{from, body.coreRadius}, delta, 1e-3f, m_scratch.triangles);
                part = hit.hit ? hit.fraction : 1.0f;
            } else if (other.shape == ShapeType::Box) {
                const glm::vec3 half = other.halfExtents + body.coreRadius;
                const Aabb box(-half, half);
                const std::optional<float> hit = intersectRayAabb(Ray(from, delta), box);
                if (hit && !box.contains(from)) {
                    part = *hit / length;
                }
            }
            if (part < 1.0f) {
                body.moved = m_moving[fixed].moved + motion * part;
            }
        }
    }

    void RotatingBodies::finish(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                                const SolidQuery& voxels, float dt) {
        // Whatever the contacts missed, the middle of a body doesn't go through something that can't move
        stopAtFixed(bodies);

        const MoveOptions options{0.0f, 1e-4f};
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            PhysicsWorld::BodyEntry& entry = bodies[i];
            RigidBody& body = *entry.body;
            const Moving& moving = m_moving[i];
            if (!body.oriented()) {
                if (entry.solved && moving.inverseMass > 0.0f) {
                    body.velocity = moving.velocity;
                    entry.motion = moving.moved;
                    if (moving.onGround) {
                        const glm::vec3 fall =
                            (settings.gravity * body.gravityScale + body.force * moving.inverseMass) * dt;
                        body.velocity += fall;
                        entry.motion += fall * dt;
                    }
                }
                continue;
            }
            if (entry.asleep) {
                continue;
            }
            body.velocity = moving.velocity;
            body.angularVelocity = moving.angularVelocity;
            body.grounded = false;
            entry.transform->rotation = moving.rotation;
            if (moving.nearVoxels) {
                const glm::vec3 half(moving.coreRadius);
                const glm::vec3& center = entry.transform->position;
                entry.transform->position +=
                    moveAabb(Aabb(center - half, center + half), moving.moved, voxels, options).moved;
            } else {
                entry.transform->position += moving.moved;
            }
        }

        for (const Contact& contact : m_contacts) {
            if (contact.peakImpulse <= 0.0f) {
                continue;
            }
            if (contact.normal.axis.y < -kGroundNormal) {
                bodies[contact.a].supported = true;
            } else if (contact.normal.axis.y > kGroundNormal && contact.b < bodies.size()) {
                bodies[contact.b].supported = true;
            }
        }
        for (PhysicsWorld::BodyEntry& entry : bodies) {
            if (entry.supported && entry.body->oriented()) {
                entry.body->grounded = true;
            }
        }
    }

} // namespace mge
