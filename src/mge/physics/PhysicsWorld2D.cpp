#include <mge/physics/PhysicsWorld2D.h>

#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mge {

    namespace {
        struct Body {
            Entity entity;
            Transform* transform;
            Collider2D* collider;
            RigidBody2D* body;
        };

        std::uint64_t key(Entity e) {
            return (std::uint64_t(e.index) << 32) | e.generation;
        }

        float approach(float value, float target, float maxDelta) {
            if (value < target) return std::min(value + maxDelta, target);
            return std::max(value - maxDelta, target);
        }

        float inverseMass(const RigidBody2D* b) {
            return b && b->mass > 0.0f ? 1.0f / b->mass : 0.0f;
        }
    } // namespace

    void PhysicsWorld2D::step(Registry& registry, CollisionWorld2D& colliders, const TileCollisionMap* tiles,
                              float dt) const {
        ScratchVector<Body> scratchBodies;
        std::vector<Body>& bodies = *scratchBodies;
        registry.each<Transform, Collider2D, RigidBody2D>(
            [&](Entity e, Transform& t, Collider2D& c, RigidBody2D& b) {
                if (c.enabled && !c.isTrigger) bodies.push_back({e, &t, &c, &b});
            });
        std::sort(bodies.begin(), bodies.end(),
                  [](const Body& a, const Body& b) { return key(a.entity) < key(b.entity); });

        // --- Integrate and sweep ---
        for (Body& body : bodies) {
            RigidBody2D& b = *body.body;
            b.grounded = false;
            if (b.mass <= 0.0f) {
                b.velocity = glm::vec2(0.0f);
                continue;
            }
            b.velocity += settings.gravity * b.gravityScale * dt;
            const float speed = glm::length(b.velocity);
            if (speed > settings.maxSpeed) b.velocity *= settings.maxSpeed / speed;

            const glm::vec2 position(body.transform->position);
            Collision2DScene scene;
            scene.tiles = tiles;
            scene.colliders = &colliders;
            scene.mask = body.collider->mask;
            scene.ignore = body.entity;
            const MoveResult2D r = moveBox2D(body.collider->at(position).bounds(), b.velocity * dt, scene);
            body.transform->position.x += r.moved.x;
            body.transform->position.y += r.moved.y;

            if ((r.hitLeft && b.velocity.x < 0.0f) || (r.hitRight && b.velocity.x > 0.0f))
                b.velocity.x = -b.velocity.x * b.restitution;
            if (r.hitCeiling && b.velocity.y < 0.0f) b.velocity.y = -b.velocity.y * b.restitution;
            if (r.grounded && b.velocity.y > 0.0f) {
                b.velocity.y = -b.velocity.y * b.restitution;
                if (std::abs(b.velocity.y) < settings.restingSpeed) b.velocity.y = 0.0f;
            }
            if (r.grounded) {
                b.grounded = true;
                const float brake = b.friction * glm::length(settings.gravity) * b.gravityScale * dt;
                b.velocity.x = approach(b.velocity.x, 0.0f, brake);
            }
            colliders.upsert(body.entity, *body.collider, glm::vec2(body.transform->position));
        }

        // --- Separate overlapping bodies (and bodies from static round colliders) ---
        Collision2DScene tileScene;
        tileScene.tiles = tiles;
        ScratchVector<Entity> touching;
        for (int iteration = 0; iteration < settings.contactIterations; ++iteration) {
            bool any = false;
            for (std::size_t i = 0; i < bodies.size(); ++i) {
                Body& a = bodies[i];
                const float invA = inverseMass(a.body);
                const Shape2D shapeA = a.collider->at(glm::vec2(a.transform->position));
                colliders.overlap(shapeA, *touching, a.collider->mask, false, a.entity);
                for (const Entity other : *touching) {
                    const auto it = std::lower_bound(
                        bodies.begin(), bodies.end(), key(other),
                        [](const Body& body, std::uint64_t k) { return key(body.entity) < k; });
                    Body* b = it != bodies.end() && it->entity == other ? &*it : nullptr;
                    if (b && b < &a) continue; // Each body pair once
                    const Collider2D* otherCollider = colliders.collider(other);
                    if (!b && otherCollider->shape == Shape2DType::Box)
                        continue; // Static boxes: the sweep did it
                    if (!b && invA == 0.0f) continue;
                    const float invB = b ? inverseMass(b->body) : 0.0f;
                    if (invA + invB <= 0.0f) continue;
                    Contact2D contact;
                    if (!overlaps(colliders.shape(a.entity).value_or(shapeA), *colliders.shape(other),
                                  &contact))
                        continue;
                    any = true;
                    const glm::vec2 n = contact.normal; // a → b
                    const float total = invA + invB;
                    auto shift = [&](Body& body, const glm::vec2& d) {
                        const glm::vec2 pos(body.transform->position);
                        const MoveResult2D r = moveBox2D(body.collider->at(pos).bounds(), d, tileScene);
                        body.transform->position.x += r.moved.x;
                        body.transform->position.y += r.moved.y;
                        colliders.move(body.entity, glm::vec2(body.transform->position));
                    };
                    if (invA > 0.0f) shift(a, -n * contact.depth * (invA / total));
                    if (b && invB > 0.0f) shift(*b, n * contact.depth * (invB / total));

                    const glm::vec2 va = a.body->velocity;
                    const glm::vec2 vb = b ? b->body->velocity : glm::vec2(0.0f);
                    const float vn = glm::dot(vb - va, n);
                    if (vn < 0.0f) {
                        const float e = std::min(a.body->restitution, b ? b->body->restitution : 0.0f);
                        const float j = -(1.0f + e) * vn / total;
                        a.body->velocity -= n * (j * invA);
                        if (b) b->body->velocity += n * (j * invB);
                    }
                    // Resting on top of the other one
                    if (n.y > 0.5f) a.body->grounded = true;
                    if (b && n.y < -0.5f) b->body->grounded = true;
                }
            }
            if (!any) break;
        }
    }

} // namespace mge
