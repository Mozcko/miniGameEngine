#include <mge/core/math/ShadowCascades.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace mge {

    std::array<float, kMaxShadowCascades + 1> cascadeSplits(float nearPlane, float maxDistance, int count,
                                                            float lambda) {
        std::array<float, kMaxShadowCascades + 1> splits{};
        count = std::clamp(count, 1, kMaxShadowCascades);
        nearPlane = std::max(nearPlane, 1e-3f);
        maxDistance = std::max(maxDistance, nearPlane * 1.01f);
        lambda = std::clamp(lambda, 0.0f, 1.0f);
        for (int i = 0; i <= count; ++i) {
            const float f = float(i) / float(count);
            const float logSplit = nearPlane * std::pow(maxDistance / nearPlane, f);
            const float uniformSplit = nearPlane + (maxDistance - nearPlane) * f;
            splits[std::size_t(i)] = lambda * logSplit + (1.0f - lambda) * uniformSplit;
        }
        for (int i = count + 1; i <= kMaxShadowCascades; ++i)
            splits[std::size_t(i)] = splits[std::size_t(count)];
        return splits;
    }

    namespace {
        // What the camera sees at a distance d: x from left to right times d, or just that if orthographic
        struct ViewExtent {
            float left, right, bottom, top;
            bool perspective;
        };

        ShadowCascades fitCascades(const glm::mat4& view, const ViewExtent& extent, float nearPlane,
                                   float maxDistance, const glm::vec3& sunDirection,
                                   const ShadowSettings& settings) {
            ShadowCascades out;
            out.count = std::clamp(settings.cascadeCount, 1, kMaxShadowCascades);
            const float dirLength = glm::length(sunDirection);
            const glm::vec3 dir = dirLength > 1e-6f ? sunDirection / dirLength : glm::vec3(0.0f, -1.0f, 0.0f);
            out.lightDirection = dir;
            const auto splits = cascadeSplits(nearPlane, maxDistance, out.count, settings.splitLambda);
            const glm::mat4 cameraWorld = glm::inverse(view);
            // Light orientation (rotation only); up must not be parallel to the light
            const glm::vec3 up =
                std::abs(dir.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::mat4 lightRotation = glm::lookAt(glm::vec3(0.0f), dir, up);
            const glm::mat4 inverseRotation = glm::inverse(lightRotation);
            const float resolution = float(std::max<std::uint32_t>(settings.resolution, 16));

            for (int c = 0; c < out.count; ++c) {
                const float n = splits[std::size_t(c)];
                const float f = splits[std::size_t(c + 1)];
                // Slice corners in view space (−Z forward), then world space
                glm::vec3 corners[8];
                int k = 0;
                for (float d : {n, f}) {
                    const float scale = extent.perspective ? d : 1.0f;
                    for (float x : {extent.left, extent.right})
                        for (float y : {extent.bottom, extent.top})
                            corners[k++] = glm::vec3(cameraWorld * glm::vec4(x * scale, y * scale, -d, 1.0f));
                }
                glm::vec3 center(0.0f);
                for (const glm::vec3& p : corners) center += p;
                center /= 8.0f;
                float radius = 0.0f;
                for (const glm::vec3& p : corners) radius = std::max(radius, glm::distance(p, center));
                radius = std::ceil(radius * 16.0f) / 16.0f; // Same size from frame to frame

                // Snap the centre to whole texels in light space
                const float texel = 2.0f * radius / resolution;
                glm::vec3 lightCenter = glm::vec3(lightRotation * glm::vec4(center, 1.0f));
                lightCenter.x = std::floor(lightCenter.x / texel) * texel;
                lightCenter.y = std::floor(lightCenter.y / texel) * texel;
                const glm::vec3 snapped = glm::vec3(inverseRotation * glm::vec4(lightCenter, 1.0f));

                const float back = radius + std::max(settings.casterPadding, 0.0f);
                const glm::mat4 lightView = glm::lookAt(snapped - dir * back, snapped, up);
                const glm::mat4 lightProj =
                    glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, back + radius);
                ShadowCascade& cascade = out.cascades[std::size_t(c)];
                cascade.viewProjection = lightProj * lightView;
                cascade.splitNear = n;
                cascade.splitFar = f;
                cascade.texelSize = texel;
            }
            return out;
        }
    } // namespace

    ShadowCascades computeShadowCascades(const glm::mat4& view, float fovY, float aspect, float nearPlane,
                                         const glm::vec3& sunDirection, const ShadowSettings& settings) {
        const float tanY = std::tan(fovY * 0.5f);
        const float tanX = tanY * aspect;
        return fitCascades(view, {-tanX, tanX, -tanY, tanY, true}, nearPlane, settings.maxDistance,
                           sunDirection, settings);
    }

    ShadowCascades computeShadowCascades(const CameraMatrices& camera, const glm::vec3& sunDirection,
                                         const ShadowSettings& settings) {
        const glm::mat4& p = camera.projection;
        const bool perspective = p[2][3] != 0.0f;
        // Where the borders x, y = ±1 of the image are
        const glm::vec2 offset = perspective ? glm::vec2(p[2]) : -glm::vec2(p[3]);
        const ViewExtent extent{(offset.x - 1.0f) / p[0][0], (offset.x + 1.0f) / p[0][0],
                                (offset.y - 1.0f) / p[1][1], (offset.y + 1.0f) / p[1][1], perspective};
        const float nearPlane = p[3][2] / p[2][2]; // Z in [0, 1]
        return fitCascades(camera.view, extent, nearPlane, nearPlane + settings.maxDistance, sunDirection,
                           settings);
    }

} // namespace mge
