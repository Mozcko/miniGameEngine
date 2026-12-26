#pragma once

#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Entity.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>

// Several cameras in one frame (#528), the headless part: which part of the screen each one gets, and the
// cameras of mirrors. SceneViews and RenderTexture (mge_graphics) draw them.
namespace mge {

    // Part of an image, as fractions of its size from the top-left corner
    struct ViewRect {
        float x = 0.0f;
        float y = 0.0f;
        float width = 1.0f;
        float height = 1.0f;
    };

    struct PixelRect {
        std::uint32_t x = 0;
        std::uint32_t y = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        glm::uvec2 size() const { return {width, height}; }
    };

    // Inside of an image of that size, at least one pixel big. Neighbours share their border: no gap between
    // them and no overlap.
    PixelRect pixelRect(const ViewRect& rect, const glm::uvec2& size);

    enum class SplitLayout {
        Columns, // Two players side by side
        Rows     // One above the other
    };

    // The part of player `index` of `count` (from 0). Three and more get a grid that is filled row by row, or
    // column by column with Rows, and whose last row (or column) is stretched if it has fewer. The whole
    // image if the index is out of range.
    ViewRect splitScreen(int count, int index, SplitLayout layout = SplitLayout::Columns);

    // The camera of an entity (its Transform or WorldTransform, and its Camera) for an image or a part of one
    // that has that size: with autoAspect its aspect is the one of that size, and not of the window. Nothing
    // if it has no camera.
    std::optional<CameraMatrices> viewCamera(Registry& registry, Entity entity, const glm::uvec2& size);
    CameraMatrices viewCamera(const glm::mat4& view, const glm::mat4& projection);

    // A flat rectangle in the world to look into or through: a mirror, a window. Half its width and half its
    // height as vectors, so that right × up points to the side it is looked at from.
    struct ViewWindow {
        glm::vec3 center{0.0f};
        glm::vec3 right{0.5f, 0.0f, 0.0f};
        glm::vec3 up{0.0f, 0.5f, 0.0f};
        glm::vec3 normal() const { return glm::normalize(glm::cross(right, up)); }
    };

    // What an eye sees through the window: its image fits exactly into the rectangle, and everything in front
    // of the window is left out. Nothing if the eye is behind it. farPlane: beyond the window.
    std::optional<CameraMatrices> windowCamera(const glm::vec3& eye, const ViewWindow& window,
                                               float farPlane = 200.0f);
    // What an eye sees in the mirror. It is the image from behind the glass, so left and right have to be
    // swapped to put it on the front: RenderTexture::finish(cmd, true), SceneView::mirrored.
    std::optional<CameraMatrices> mirrorCamera(const glm::vec3& eye, const ViewWindow& mirror,
                                               float farPlane = 200.0f);

} // namespace mge
