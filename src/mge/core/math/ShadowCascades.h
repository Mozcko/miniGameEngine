#pragma once

#include <mge/core/ecs/Camera.h>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>

// Cascaded shadow maps for the sun (#211), the headless part: where each cascade starts and ends along the
// view, and the light's orthographic view-projection that covers it. Each cascade is fitted to a bounding
// sphere of its slice of the camera frustum (its size doesn't change when the camera turns) and snapped to
// whole shadow-map texels (it doesn't shimmer when the camera moves). Depth range [0, 1] (SDL GPU).
namespace mge {

    inline constexpr int kMaxShadowCascades = 4;

    struct ShadowSettings {
        bool enabled = false; // Off by default (low settings); MeshRenderer ignores shadows when off
        std::uint32_t resolution = 2048; // Per cascade (square)
        int cascadeCount = 3;            // 1..4
        float splitLambda = 0.75f;       // 0 = uniform splits, 1 = logarithmic (more detail near the camera)
        float maxDistance = 60.0f;       // Shadows fade out at this view distance
        float depthBias = 0.0008f;       // Light-space depth bias (against acne)
        float normalOffset = 1.5f;       // Receiver offset along the normal, in shadow texels (against acne)
        float casterPadding = 40.0f;     // Extra depth toward the sun, so casters outside the view still cast
        // Shadowed spot light (#212): depth bias (perspective depth) and receiver offset along the normal
        // (world units)
        float spotDepthBias = 0.00015f;
        float spotNormalOffset = 0.03f;
        // Local light shadows (#365): at most this many shadow-casting point/spot lights get tiles in the
        // shadow atlas (an extra layer of `resolution`², split into atlasTiles × atlasTiles tiles; a spot
        // takes 1, a point 6). 0 = none
        int localLights = 4;
        int atlasTiles = 4; // Per side, 1–4 (16 tiles of resolution / 4 at most)
    };

    struct ShadowCascade {
        glm::mat4 viewProjection{1.0f}; // World → light clip space
        float splitNear = 0.0f;         // View distance where the cascade starts
        float splitFar = 0.0f;          // …and ends
        float texelSize = 0.0f;         // World units per shadow-map texel
    };

    struct ShadowCascades {
        int count = 0;
        std::array<ShadowCascade, kMaxShadowCascades> cascades{};
        glm::vec3 lightDirection{0.0f, -1.0f, 0.0f}; // Direction the light travels
    };

    // View distances of the cascade boundaries: count + 1 values from nearPlane to maxDistance
    // (practical split scheme: lambda × logarithmic + (1 − lambda) × uniform)
    std::array<float, kMaxShadowCascades + 1> cascadeSplits(float nearPlane, float maxDistance, int count,
                                                            float lambda);

    // view: the camera's view matrix; fovY (radians), aspect and nearPlane: its perspective projection.
    // sunDirection: the direction sunlight travels (Lighting::sunDirection)
    ShadowCascades computeShadowCascades(const glm::mat4& view, float fovY, float aspect, float nearPlane,
                                         const glm::vec3& sunDirection, const ShadowSettings& settings);
    // For any camera, also an orthographic one or a mirror's (#528). maxDistance counts from its near plane.
    ShadowCascades computeShadowCascades(const CameraMatrices& camera, const glm::vec3& sunDirection,
                                         const ShadowSettings& settings);

} // namespace mge
