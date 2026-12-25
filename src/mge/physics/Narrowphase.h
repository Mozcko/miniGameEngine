#pragma once

#include <mge/core/math/Geometry.h>
#include <mge/physics/GridQuery.h>
#include <mge/physics/RigidBody.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace mge {

    // Contacts between two shapes in any orientation (#507). Internal to mge_physics: not installed.

    // A shape at a place in the world
    struct PlacedShape {
        ShapeType type = ShapeType::Box;
        glm::vec3 halfExtents{0.5f}; // Box
        float radius = 0.0f;         // Sphere, Capsule
        float halfLength = 0.0f;     // Capsule: from the center to the center of a cap
        const MeshCollider* mesh = nullptr;
        glm::vec3 position{0.0f};
        glm::mat3 rotation{1.0f};

        static PlacedShape of(const RigidBody& body, const glm::vec3& position, const glm::quat& rotation);
    };

    struct ContactPoint {
        glm::vec3 position{0.0f};           // Halfway between the two surfaces
        glm::vec3 normal{0.0f, 1.0f, 0.0f}; // From A towards B
        float separation = 0.0f;            // Negative when they overlap
    };

    // Lists that the queries reuse, so that a step doesn't allocate
    struct NarrowphaseScratch {
        std::vector<std::uint32_t> triangles;
        std::vector<std::uint8_t> solid;
        std::vector<std::uint8_t> taken;
        std::vector<ContactPoint> points;
    };

    // Adds the contact points of A and B that are at most `margin` apart. Up to 4 per pair of convex shapes;
    // a mesh, which has to be A, adds up to 5 per direction that it faces. `velocity` is the one of B seen
    // from A: boxes that slide along a surface don't trip over an edge in it.
    void collideShapes(const PlacedShape& a, const PlacedShape& b, const glm::vec3& velocity, float margin,
                       std::vector<ContactPoint>& out, NarrowphaseScratch& scratch);

    // The same against the solid blocks of `region`. The normals go from the blocks towards the shape. Flat
    // ground made of many blocks acts as one surface: nothing catches on the edges between them.
    // Returns false when there is no solid block in the region.
    bool collideBlocks(const SolidQuery& isSolid, const Aabb& region, const PlacedShape& shape,
                       const glm::vec3& velocity, float margin, std::vector<ContactPoint>& out,
                       NarrowphaseScratch& scratch);

} // namespace mge
