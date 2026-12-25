#pragma once

#include <mge/physics/MeshCollider.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/SoftBody.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mge {

    // Where an entity is, for what is pinned to it: its Transform, or its WorldTransform if it has a parent.
    // False if it has none.
    bool softPinPose(Registry& registry, Entity entity, glm::vec3& position, glm::quat& rotation);

    // Internal: moves the ropes and cloths (#512), after the rigid bodies. Position-based dynamics with small
    // steps (XPBD): each one moves the particles and then puts them back at their distances. A rope, and each
    // row and column of a cloth, is solved exactly from end to end, so it doesn't stretch however long it is.
    // What each particle may touch is found once per step, as planes that move with what they belong to.
    class SoftBodies {
    public:
        void step(Registry& registry, const std::vector<PhysicsWorld::BodyEntry>& bodies,
                  const PhysicsSettings& settings, const SolidQuery& voxels, float dt, JobSystem* jobs);

    private:
        // Something that they collide with, at the start and at the end of the step
        struct Obstacle {
            ShapeType shape = ShapeType::Box;
            glm::vec3 halfExtents{0.0f};
            float radius = 0.0f;
            float reach = 0.0f; // Capsule: from its center to that of a cap
            const MeshCollider* mesh = nullptr;
            float friction = 0.5f;
            glm::vec3 before{0.0f}, after{0.0f};
            glm::quat turnedBefore{1.0f, 0.0f, 0.0f, 0.0f}, turnedAfter{1.0f, 0.0f, 0.0f, 0.0f};
            bool moves = false;
            Aabb bounds; // Of the whole step
        };

        // The nearest point of something to a particle
        struct Touch {
            glm::vec3 point{0.0f};
            glm::vec3 normal{0.0f, 1.0f, 0.0f};
            float distance = 0.0f;  // Negative inside
            glm::vec3 motion{0.0f}; // Of the point, during the step
            float friction = 0.5f;
        };

        // A plane that a particle, or a place between it and the next one, can't cross
        struct Contact {
            std::uint32_t particle = 0;
            float along = 0.0f; // 0 = the particle, 1 = the next one
            glm::vec3 normal{0.0f, 1.0f, 0.0f};
            float offset = 0.0f;
            glm::vec3 motion{0.0f};
            float friction = 0.0f;
        };

        // One soft body during a step
        struct Work {
            SoftBody* soft = nullptr;
            bool checking = false;         // Asleep, having a look at whether it still rests
            std::vector<float> free;       // 1, or 0 if pinned
            std::vector<float> loads;      // On each particle, during a substep
            std::vector<glm::vec3> goals;  // Where a pinned one ends up
            std::vector<glm::vec3> pushes; // Acceleration by the wind
            std::vector<glm::vec3> start;  // Positions at the start of the substep
            std::vector<Contact> contacts;
            std::vector<glm::vec3> walls; // Normal of what each particle leans on, or 0
            // Of a chain: directions of its links, and which way they move their two particles
            std::vector<glm::vec3> links, froms, tos;
            std::vector<float> pull, ratio;
            // For its bending
            std::vector<glm::vec3> bends;
            std::vector<float> nearer, farther, pivots;
        };

        void findObstacles(Registry& registry, const std::vector<PhysicsWorld::BodyEntry>& bodies, float dt);
        // False if it goes on sleeping
        bool prepare(Registry& registry, Work& work, const PhysicsSettings& settings);
        void findContacts(Work& work, const PhysicsSettings& settings, const SolidQuery& voxels, float dt);
        void addTouch(const Touch& touch);
        void touchVoxels(const glm::vec3& position, const glm::vec3& way, float reach,
                         const SolidQuery& voxels);
        void touchObstacle(const Obstacle& obstacle, const glm::vec3& position, float reach);

        static void blow(Work& work, const glm::vec3& wind, float dt);
        static void solve(Work& work, const PhysicsSettings& settings, float dt);
        static void solveChain(Work& work, std::size_t first, std::size_t stride, std::size_t count,
                               float length, float give);
        static void solveBending(Work& work, std::size_t first, std::size_t stride, std::size_t count,
                                 float give);
        static void leave(Work& work, float dt);
        static void solveContacts(Work& work, float time, float share);
        static void rest(SoftBody& soft, const Work& work, const PhysicsSettings& settings, float dt);

        std::vector<Obstacle> m_obstacles;
        std::vector<std::uint32_t> m_near;
        std::vector<Work> m_work; // Those of the step before stay, for their memory
        std::size_t m_workCount = 0;
        std::array<Touch, 16> m_touches; // Nearest first
        std::size_t m_touchCount = 0;
        std::vector<ShapeContact> m_triangles;
        std::vector<std::uint32_t> m_candidates;
    };

} // namespace mge
