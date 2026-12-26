#include <mge/core/View.h>

#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace mge {

    PixelRect pixelRect(const ViewRect& rect, const glm::uvec2& size) {
        const auto along = [](float start, float length, std::uint32_t pixels) {
            const auto border = [&](float fraction) {
                const float clamped = std::clamp(fraction, 0.0f, 1.0f);
                return static_cast<std::uint32_t>(std::lround(clamped * static_cast<float>(pixels)));
            };
            if (pixels == 0 || !std::isfinite(start) || !std::isfinite(length)) return std::pair(0u, pixels);
            const std::uint32_t first = std::min(border(start), pixels - 1);
            return std::pair(first, std::max(border(start + length), first + 1) - first);
        };
        const auto [x, width] = along(rect.x, rect.width, size.x);
        const auto [y, height] = along(rect.y, rect.height, size.y);
        return {x, y, width, height};
    }

    ViewRect splitScreen(int count, int index, SplitLayout layout) {
        if (count <= 1 || index < 0 || index >= count) return {};
        int perLine = 1;
        while (perLine * perLine < count) perLine++;
        const int lines = (count + perLine - 1) / perLine;
        const int line = index / perLine;
        const int inLine = std::min(perLine, count - line * perLine);
        // Along the line and across the lines
        const float length = 1.0f / static_cast<float>(inLine);
        const float thickness = 1.0f / static_cast<float>(lines);
        const float along = static_cast<float>(index % perLine) * length;
        const float across = static_cast<float>(line) * thickness;
        if (layout == SplitLayout::Rows) return {across, along, thickness, length};
        return {along, across, length, thickness};
    }

    std::optional<CameraMatrices> viewCamera(Registry& registry, Entity entity, const glm::uvec2& size) {
        const Camera* found = registry.tryGet<Camera>(entity);
        if (!found) return std::nullopt;
        glm::mat4 world(1.0f);
        if (const WorldTransform* transform = registry.tryGet<WorldTransform>(entity)) {
            world = transform->matrix;
        } else if (const Transform* local = registry.tryGet<Transform>(entity)) {
            world = local->localMatrix();
        } else {
            return std::nullopt;
        }
        Camera camera = *found;
        if (camera.autoAspect && size.x > 0 && size.y > 0)
            camera.aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
        return cameraMatrices(world, camera, size);
    }

    CameraMatrices viewCamera(const glm::mat4& view, const glm::mat4& projection) {
        CameraMatrices result;
        result.view = view;
        result.projection = projection;
        result.viewProjection = projection * view;
        result.position = glm::vec3(glm::inverse(view)[3]);
        result.frustum = Frustum::fromViewProjection(result.viewProjection, DepthRange::ZeroToOne);
        return result;
    }

    std::optional<CameraMatrices> windowCamera(const glm::vec3& eye, const ViewWindow& window,
                                               float farPlane) {
        const float halfWidth = glm::length(window.right);
        const float halfHeight = glm::length(window.up);
        const glm::vec3 cross = glm::cross(window.right, window.up);
        // Parallel sides rarely give exactly 0, above all with fused multiply-adds (ARM)
        if (!(glm::length(cross) > 1e-4f * halfWidth * halfHeight)) return std::nullopt;
        const glm::vec3 back = glm::normalize(cross); // The camera looks to -back
        const glm::vec3 right = window.right / halfWidth;
        const glm::vec3 up = glm::cross(back, right);
        const float distance = glm::dot(eye - window.center, back);
        if (!(distance > 1e-4f)) return std::nullopt;

        // The near plane is the window itself, so the frustum isn't symmetric
        const glm::vec3 center = window.center - eye;
        const float x = glm::dot(center, right);
        const float y = glm::dot(center, up);
        const float farther = distance + std::max(farPlane, 1e-3f);
        glm::mat4 projection(0.0f);
        projection[0][0] = distance / halfWidth;
        projection[1][1] = distance / halfHeight;
        projection[2][0] = x / halfWidth;
        projection[2][1] = y / halfHeight;
        projection[2][2] = farther / (distance - farther);
        projection[2][3] = -1.0f;
        projection[3][2] = distance * farther / (distance - farther);

        glm::mat4 view(1.0f);
        for (int i = 0; i < 3; i++) {
            view[i][0] = right[i];
            view[i][1] = up[i];
            view[i][2] = back[i];
        }
        view[3] = glm::vec4(-glm::dot(right, eye), -glm::dot(up, eye), -glm::dot(back, eye), 1.0f);
        CameraMatrices result = viewCamera(view, projection);
        result.position = eye;
        return result;
    }

    std::optional<CameraMatrices> mirrorCamera(const glm::vec3& eye, const ViewWindow& mirror,
                                               float farPlane) {
        const glm::vec3 cross = glm::cross(mirror.right, mirror.up);
        if (!(glm::length(cross) > 0.0f)) return std::nullopt;
        const glm::vec3 normal = glm::normalize(cross);
        const float distance = glm::dot(eye - mirror.center, normal);
        if (!(distance > 0.0f)) return std::nullopt;
        // From the eye's reflection, through the glass
        return windowCamera(eye - 2.0f * distance * normal, {mirror.center, -mirror.right, mirror.up},
                            farPlane);
    }

} // namespace mge
