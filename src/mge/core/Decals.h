#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Transform.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Decals (#524), headless: pictures projected onto whatever is inside a box, such as bullet holes, blood or
// signs. Here are the component and where the boxes are; DecalSet in mge_graphics has their materials and
// MeshRenderer applies them to the surfaces before the lighting.
namespace mge {

    class Registry;
    class World;

    // Component (with a Transform: the middle of the box). The picture looks along the +Z of the entity, so
    // it is projected toward −Z, with its up along +Y. decalTransform() places it on a surface.
    struct Decal {
        std::string material;             // Name given to DecalSet::setMaterial
        glm::vec3 size{1.0f, 1.0f, 0.5f}; // Width, height, and depth of what it covers
        glm::vec4 color{1.0f};            // Times that of the material; a: opacity
        float maxAngle = 80.0f; // Surfaces turned away by more degrees than this don't get it. 180: all do
        std::int32_t order = 0; // Higher ones cover lower ones; at the same order, newer ones
        float lifetime = 0.0f;  // Seconds until addDecalSystem destroys the entity; 0 = never
        float fade = 1.0f;      // Of those, how many it takes to disappear
        float age = 0.0f;       // Written by addDecalSystem
        bool enabled = true;
    };

    // One decal in the world, ready for the renderer
    struct PlacedDecal {
        glm::mat4 toBox{1.0f}; // World to the box, where x, y and z are in [-0.5, 0.5]
        glm::vec3 center{0.0f};
        float radius = 0.0f; // Of the sphere around the box
        glm::vec4 color{1.0f};
        float maxAngle = 80.0f;
        std::int32_t order = 0;
        float age = 0.0f;
        std::string_view material; // Of the component: valid until it changes
    };

    // Every enabled Decal with a Transform (WorldTransform when present) that can be seen, in the order in
    // which they cover each other: the last one is on top
    void gatherDecals(Registry& registry, std::vector<PlacedDecal>& out);

    // On a surface at `point` (e.g. of a raycast), facing along its normal. Upright on a wall, and on a floor
    // with its up toward −Z; `angle` turns it counter-clockwise, in degrees
    Transform decalTransform(const glm::vec3& point, const glm::vec3& normal, float angle = 0.0f);
    // A new entity with the decal there
    Entity placeDecal(Registry& registry, const Decal& decal, const glm::vec3& point, const glm::vec3& normal,
                      float angle = 0.0f);

    // Update phase: decals get older, and those with a lifetime end
    void addDecalSystem(World& world);
    void stepDecals(Registry& registry, float dt);

} // namespace mge
