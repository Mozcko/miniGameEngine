#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/SpatialHash.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <vector>

namespace mge {

    // The rotating bodies that are at rest, for RotatingBodies (#508). Internal to mge_physics: not
    // installed.
    //
    // Bodies fall asleep in islands, which are bodies that touch each other, and an island wakes up whole.
    // Everything that can disturb one is checked here except contacts, which are up to RotatingBodies.
    class SleepingBodies {
    public:
        // First thing in a step: sets BodyEntry::asleep, and wakes the islands of bodies that were changed,
        // moved, pushed or removed, or that rest on something that was, or on blocks that aren't the same.
        // The awake ones never have RigidBody::sleeping set.
        void update(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                    const SolidQuery& voxels);

        // Indices of the sleeping bodies whose bounds touch `box`, in order
        void query(const Aabb& box, std::vector<std::uint32_t>& found) const;

        // Wakes an island at the next call to wakeMarked(), which returns whether there was any
        void mark(const PhysicsWorld::BodyEntry& body);
        bool wakeMarked(std::vector<PhysicsWorld::BodyEntry>& bodies);
        // The islands of the last wakeMarked(), sorted
        bool wokeUp(std::uint32_t island) const;
        void clearWoken() { m_woken.clear(); }

        // New islands: bodies with add(), then what they touch that isn't in the island, and end()
        std::uint32_t newIsland() { return ++m_lastIsland; }
        void add(PhysicsWorld::BodyEntry& body, std::uint32_t island, const SolidQuery& voxels);
        void addSupport(const PhysicsWorld::BodyEntry& support, std::uint32_t island);
        void end();

        std::size_t size() const { return m_sleepers.size(); }
        void reserve(std::size_t bodies);

    private:
        static constexpr std::uint32_t kNoBody = 0xFFFFFFFFu;

        struct Sleeper {
            Entity entity;
            std::uint32_t island = 0;
            std::uint32_t body = 0; // Its index in this step
            glm::vec3 position{0.0f};
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
            Aabb bounds;
            std::uint32_t blocks = 0; // Which blocks around it are solid
        };
        struct Support {
            Entity entity;
            std::uint32_t island = 0;
            glm::vec3 position{0.0f};
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        };

        void rebuildHash(float cellSize);

        std::vector<Sleeper> m_sleepers; // By entity
        std::vector<Support> m_supports; // By entity and island
        std::vector<std::uint32_t> m_marked;
        std::vector<std::uint32_t> m_woken;
        SpatialHash m_hash{2.0f}; // Of indices into m_sleepers
        std::vector<std::uint32_t> m_large;
        std::uint32_t m_lastIsland = 0;
        std::uint32_t m_turn = 0; // Whose blocks to look at
        glm::vec3 m_gravity{0.0f};
        bool m_changed = false; // The hash is out of date
    };

} // namespace mge
