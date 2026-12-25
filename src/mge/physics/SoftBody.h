#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/procgen/MeshData.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mge {

    class Registry;

    // Holds a particle of a SoftBody to a place of an entity, that it follows, or of the world.
    struct SoftPin {
        std::uint32_t particle = 0;
        Entity entity = kNullEntity; // kNullEntity = the world
        glm::vec3 offset{0.0f};      // In the space of the entity (without its scale), or of the world
    };

    // ECS component (#512): a rope, or a cloth. It is a grid of particles, of one row for a rope, that keep
    // their distances. PhysicsWorld::step moves them. They are in world space, so the entity needs no
    // Transform. Good for ropes of up to some 300 particles and cloths of up to some 40 x 40.
    //
    // They collide with voxels, rigid bodies and characters, but don't push them: to hang or tow a rigid
    // body use joints (a DistanceJointDesc with minDistance = 0 is a rope), with a SoftBody to show it.
    struct SoftBody {
        int columns = 0; // Particle (column, row) is positions[row * columns + column]
        int rows = 1;
        glm::vec2 spacing{0.1f}; // Distance to the next particle in a row, and in a column

        float radius = 0.02f; // Half the thickness, kept from what it touches
        float mass = 1.0f;    // Of the whole. Only wind and the settings below notice it.
        float friction = 0.5f;
        float gravityScale = 1.0f;
        float damping = 0.3f; // Speed that it loses, 1/s
        float drag = 1.0f;    // How much air slows it down and wind (PhysicsSettings::wind) pushes it

        float stretch = 0.0f; // Rope: share that it gets longer per N. Cloth: per N on each metre
        float shear = 0.02f;  // Cloth: how much its squares give into rhombs, m/N. More = softer folds
        float stiffness =
            0.0f; // Against bending: N·m² for a rope (1 = a hose), N·m for a cloth (0.01 = canvas)

        std::vector<SoftPin> pins;
        std::vector<glm::vec3> positions;
        std::vector<glm::vec3> velocities;        // m/s. The step fills it in, at 0, if it is missing
        std::vector<glm::vec3> previousPositions; // For render interpolation using alpha. As well

        // At rest it sleeps until a pin moves or something moves near it. Every few steps it also has a look
        // at the rest: blocks, wind, gravity.
        bool canSleep = true;
        bool sleeping = false; // Only read. wake() ends it.
        // For the solver
        float restTime = 0.0f;
        int skippedSteps = 0;
        std::vector<float> loads;

        // From `from` to `to`. length 0 = the distance between them; if longer it hangs down. It isn't
        // pinned.
        static SoftBody rope(const glm::vec3& from, const glm::vec3& to, int particles, float length = 0.0f,
                             float ropeRadius = 0.03f, float ropeMass = 1.0f);
        // A rectangle, from its corner (0, 0) along `right`, with `clothColumns` particles, and along `down`
        static SoftBody cloth(const glm::vec3& corner, const glm::vec3& right, const glm::vec3& down,
                              int clothColumns, int clothRows, float clothMass = 1.0f);

        std::uint32_t particle(int column, int row = 0) const {
            return static_cast<std::uint32_t>(row * columns + column);
        }
        // Holds the particle where it is now: to the world, or to an entity with a Transform. Again = moves
        // the pin.
        void pin(std::uint32_t index);
        void pin(std::uint32_t index, Registry& registry, Entity entity);
        void unpin(std::uint32_t index);
        bool pinned(std::uint32_t index) const;

        // All of it at once, with the pins to the world: teleports, floating origins
        void shift(const glm::vec3& offset);
        void wake() {
            sleeping = false;
            restTime = 0.0f;
        }
        // Whether it has as many positions as its grid needs. Otherwise the step leaves it alone.
        bool valid() const;
    };

    struct SoftMeshOptions {
        int sides = 8;     // Of a rope
        int smoothing = 2; // Of a rope: pieces drawn between two particles
        glm::vec4 color{1.0f};
        glm::vec2 uvScale{1.0f}; // Cloth: the whole of it is 0..uvScale. Rope: around, and per metre
    };

    // Mesh of a soft body in world space, between its last two steps (alpha 0..1). A cloth has two faces, a
    // rope is a tube. Replaces `out`, and allocates only if it grows. Draw it with a DynamicMesh
    // (mge_graphics).
    void buildSoftBodyMesh(const SoftBody& soft, float alpha, MeshData& out,
                           const SoftMeshOptions& options = {});

} // namespace mge
