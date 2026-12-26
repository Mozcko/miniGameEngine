#pragma once

#include <mge/core/ecs/Entity.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// Reflection probes (#526), headless: what a place looks like in all directions, for the surfaces around it
// that reflect. Here are the component and where the probes are; ReflectionProbes in mge_graphics takes the
// pictures.
namespace mge {

    class Registry;

    // Component (with a Transform). Its box is around the entity and turns with it; give a room one that ends
    // at the walls, as the reflections are placed as if they were on its sides.
    struct ReflectionProbe {
        glm::vec3 size{10.0f};
        glm::vec3 offset{0.0f}; // From the middle of the box to where the picture is taken, along its axes
        float blend = 0.5f;     // Outside of its sides it fades over this many metres into what is there
                                // otherwise: a larger probe, or the environment
        float intensity = 1.0f;
        float diffuse = 0.0f;      // How much it also replaces the ambient light, 0 to 1: for rooms that the
                                   // light of the sky doesn't reach
        bool boxProjection = true; // False: as if everything were far away (outside)
        bool enabled = true;
        std::uint32_t layers = 0xffffffffu; // SceneView::layers of its pictures
        std::uint32_t revision = 0;         // Change it to have the picture taken again
    };

    // One probe in the world, ready for the renderer
    struct PlacedReflectionProbe {
        Entity entity = kNullEntity;
        glm::mat4 toBox{1.0f};    // World to the box, where x, y and z are in [-1, 1]
        glm::vec3 halfSize{0.0f}; // In metres
        glm::vec3 center{0.0f};
        glm::vec3 position{0.0f}; // Where the picture is taken
        ReflectionProbe probe;
    };

    // Every enabled ReflectionProbe with a Transform (WorldTransform when present), the smallest first: that
    // is the order in which they cover each other
    void gatherReflectionProbes(Registry& registry, std::vector<PlacedReflectionProbe>& out);

    // How much of the reflections at a point come from this probe alone, 0 to 1
    float reflectionProbeWeight(const PlacedReflectionProbe& probe, const glm::vec3& point);
    // Where to look into the picture for what a ray from `point` along `direction` sees
    glm::vec3 reflectionProbeLookup(const PlacedReflectionProbe& probe, const glm::vec3& point,
                                    const glm::vec3& direction);

} // namespace mge
