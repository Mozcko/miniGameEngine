#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

// Local lights (#212), headless: point and spot light components, gathered once per frame into a flat list
// for MeshRenderer::setLocalLights, which sorts them into the clusters of the view (LightGrid.h, #520). Light
// reaches 0 at `range` with a smooth falloff: (1 − (d / range)²)².
namespace mge {

    class Registry;

    // Component (with a Transform: position)
    struct PointLight {
        glm::vec3 color{1.0f, 0.8f, 0.6f};
        float intensity = 1.0f;
        float range = 6.0f;
        bool enabled = true;
        bool castsShadow = false; // Shadowed through ShadowMap's atlas (#365; 6 tiles: one per cube face)
    };

    // Component (with a Transform: position, and it shines along the rotation's −Z)
    struct SpotLight {
        glm::vec3 color{1.0f};
        float intensity = 2.0f;
        float range = 12.0f;
        float innerAngle = 20.0f; // Degrees from the axis: full intensity inside
        float outerAngle = 30.0f; // Fades to 0 here
        bool enabled = true;
        bool castsShadow = false; // Shadowed through ShadowMap's atlas (#365; 1 tile)
    };

    // One light in world space, ready for the renderer
    struct LocalLight {
        glm::vec3 position{0.0f};
        float range = 6.0f;
        glm::vec3 color{1.0f}; // Already × intensity
        glm::vec3 direction{0.0f, 0.0f, -1.0f};
        float cosInner = -2.0f; // ≤ −1: point light (no cone)
        float cosOuter = -2.0f;
        bool castsShadow =
            false;            // Wants a shadow (#365): ShadowMap gives the most important ones atlas tiles
        std::uint32_t id = 0; // Stable identity across frames (gatherLocalLights: from the entity); 0 = none

        bool isSpot() const { return cosOuter > -1.0f; }
        static LocalLight point(const glm::vec3& position, const glm::vec3& color, float intensity,
                                float range);
        static LocalLight spot(const glm::vec3& position, const glm::vec3& direction, const glm::vec3& color,
                               float intensity, float range, float innerDegrees, float outerDegrees);
    };

    // Smooth range attenuation used by the shaders: 1 at the light, 0 at range
    float localLightAttenuation(float distance, float range);

    // Every enabled PointLight / SpotLight with a Transform (WorldTransform when present), in entity order
    void gatherLocalLights(Registry& registry, std::vector<LocalLight>& out);

    // Of selectLocalLights
    constexpr std::size_t kMaxLightsPerDraw = 32;

    // Indices of the (up to `maxLights`) lights that reach a sphere, strongest first (estimated brightness at
    // the sphere's nearest point; spots also by whether the sphere is inside their cone). Ties keep list
    // order. Returns the count written to `out`. For a game's own renderer or logic (which lamps shine on
    // this character?): MeshRenderer doesn't need it since #520.
    std::size_t selectLocalLights(const std::vector<LocalLight>& lights, const glm::vec3& center,
                                  float radius, std::uint32_t* out,
                                  std::size_t maxLights = kMaxLightsPerDraw);

} // namespace mge
