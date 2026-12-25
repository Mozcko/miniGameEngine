#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/physics/Joints2D.h>
#include <mge/physics/Narrowphase2D.h>
#include <mge/physics/PhysicsWorld2D.h>
#include <mge/physics/SolverBody.h>
#include <mge/physics/SpatialHash.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace mge {

    struct Transform;

    // PhysicsWorld2D::step when something rotates (#510). Internal to mge_physics: not installed.
    //
    // The method is the one of RotatingBodies (ADR 0015) in the plane: contacts found once per step, a bit
    // before they happen, and then small steps with warm starting, soft contacts and joints. Colliders that
    // aren't bodies take part too, and push what is on them by what they moved since the last step.
    class RotatingBodies2D {
    public:
        void step(Registry& registry, CollisionWorld2D& colliders, const TileCollisionMap* tiles,
                  const Physics2DSettings& settings, float dt, Joints2D* joints);
        std::size_t sleepingCount() const { return m_sleepers.size(); }

    private:
        // A solid collider
        struct Solid {
            RigidBody2D* body = nullptr; // Null if it isn't one, or it can't move
            Transform* transform = nullptr;
            const Collider2D* collider = nullptr;
            Hull2D hull; // At the start of the step
            Rect2 reach; // And where it goes
            float inner = 0.0f;
            float outer = 0.0f;
            bool moves = false; // Isn't a body, but the game moved it
            bool asleep = false;
        };

        struct Row {
            glm::vec2 axis{0.0f};
            float turnA = 0.0f; // Offset × axis
            float turnB = 0.0f;
            float mass = 0.0f; // Impulse that changes the relative velocity by 1
            float impulse = 0.0f;
        };
        struct Contact {
            std::uint32_t a = 0; // Indices into m_moving. The last one is the ground.
            std::uint32_t b = 0;
            Row normal; // From A to B
            Row tangent;
            glm::vec2 offsetA{0.0f}; // From the center of A, at the start of the step
            glm::vec2 offsetB{0.0f};
            // Without the rounding, which doesn't turn with the shape: a ball that rolls doesn't sink
            glm::vec2 coreA{0.0f};
            glm::vec2 coreB{0.0f};
            float separation = 0.0f;
            float friction = 0.0f;
            float restitution = 0.0f;
            float approach = 0.0f; // Normal velocity at the start of the step
            float peakImpulse = 0.0f;
            float level = 0.0f; // Of the one-way platform
            bool oneWay = false;
            Softness soft;
        };
        // A contact of the last step, to start from its impulses
        struct Remembered {
            Entity a;
            Entity b; // kNullEntity: the ground
            glm::vec2 localA{0.0f};
            glm::vec2 localB{0.0f};
            glm::vec2 normal{0.0f};
            float normalImpulse = 0.0f;
            float tangentImpulse = 0.0f;
            float level = 0.0f;
            bool oneWay = false;
            std::uint32_t island = 0; // Of the bodies, if they sleep
        };

        struct Island { // One per body; those of an island share the root's
            std::uint32_t parent = 0;
            std::uint32_t id = 0;
            bool touching = false;
            bool restless = false;
            bool supported = false;
        };
        struct Sleeper {
            Entity entity;
            std::uint32_t island = 0;
            glm::vec2 position{0.0f};
            float angle = 0.0f;
            std::uint32_t tiles = 0; // The shapes of those around it
        };
        struct Support { // What an island rests on or hangs from
            Entity entity;
            std::uint32_t island = 0;
            glm::vec2 position{0.0f};
            float angle = 0.0f;
        };

        void reserve();
        void collect(Registry& registry, const CollisionWorld2D& colliders, const Physics2DSettings& settings,
                     float dt);
        void wakeChanged(const TileCollisionMap* tiles, const Physics2DSettings& settings);
        void findPairs(const Physics2DSettings& settings, float dt);
        void wakeTouched(const Physics2DSettings& settings, float dt);
        void wake(std::uint32_t island) { m_woken.push_back(island); }
        bool wakeMarked();
        void prepareBodies(const Physics2DSettings& settings);
        void findContacts(const TileCollisionMap* tiles, const Physics2DSettings& settings, float dt);
        Manifold2D collide(std::uint32_t a, std::uint32_t b, const Physics2DSettings& settings,
                           float dt) const;
        void addContacts(std::uint32_t a, std::uint32_t b, const Manifold2D& manifold,
                         const GroundEdge* oneWay);
        bool wasOn(std::uint32_t a, std::uint32_t b, const GroundEdge& platform, float slop) const;
        void recall(std::size_t firstContact, const Physics2DSettings& settings);
        void prepareContacts(float h);
        void integrateVelocities(float h, float maxSpeed);
        void integratePositions(float h);
        void warmStart();
        void solve(float h, bool pushOut, float maxPush);
        void bounce(const Physics2DSettings& settings);
        void stopAtFixed(const TileCollisionMap* tiles);
        void finish(CollisionWorld2D& colliders, const TileCollisionMap* tiles, float dt);
        void fallAsleep(const TileCollisionMap* tiles, const Physics2DSettings& settings, float dt,
                        const Joints2D* joints);
        void remember();
        std::uint32_t rootOf(std::uint32_t body);
        std::uint32_t tilesAround(const TileCollisionMap* tiles, const Hull2D& hull, float slop) const;
        bool isFixed(std::uint32_t i) const { return !m_solids[i].body || m_solids[i].asleep; }
        std::uint32_t ground() const { return static_cast<std::uint32_t>(m_solids.size()); }
        float relativeVelocity(const Contact& contact, const Row& row) const;
        void apply(const Contact& contact, const Row& row, float impulse);
        std::pair<const Remembered*, const Remembered*> rememberedOf(Entity a, Entity b) const;

        std::vector<Solid> m_solids; // Sorted by entity
        std::vector<Joints2D::Frame> m_frames;
        std::vector<SolverBody2D> m_moving; // One more, for the ground
        SpatialHash m_hash{2.0f};
        std::vector<std::uint32_t> m_large;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_pairs;
        std::vector<GroundEdge> m_edges;
        std::vector<Contact> m_contacts;
        std::vector<Remembered> m_remembered; // Sorted by the two entities
        std::vector<Remembered> m_newlyRemembered;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_nearFixed;

        std::vector<Island> m_islands;
        std::vector<Sleeper> m_sleepers; // Sorted by entity
        std::vector<Support> m_supports;
        std::vector<std::uint32_t> m_woken;
        std::vector<std::uint32_t> m_disturbed;
        std::uint32_t m_lastIsland = 0;
        std::uint32_t m_turn = 0; // Whose tiles to look at
        glm::vec2 m_gravity{0.0f};
    };

} // namespace mge
