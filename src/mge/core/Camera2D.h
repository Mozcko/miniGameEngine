#pragma once

#include <glm/glm.hpp>

#include <cstdint>

// 2D camera for scrolling games (#232): world ↔ screen transforms, zoom, follow with a deadzone, level
// bounds, screen shake and pixel-perfect snapping. Headless math; draw with Renderer2D using worldToScreen().
// The world uses the same orientation as the screen: x right, y down (like Renderer2D's logical pixels).
namespace mge {

    struct Rect2 {
        glm::vec2 min{0.0f};
        glm::vec2 max{0.0f};
        glm::vec2 size() const { return max - min; }
        glm::vec2 center() const { return (min + max) * 0.5f; }
        bool contains(const glm::vec2& p) const {
            return p.x >= min.x && p.y >= min.y && p.x <= max.x && p.y <= max.y;
        }
    };

    class Camera2D {
    public:
        glm::vec2 position{0.0f};            // World point at the centre of the view
        float zoom = 1.0f;                   // Screen pixels per world unit
        float rotation = 0.0f;               // Radians, clockwise on screen
        glm::vec2 viewport{1280.0f, 720.0f}; // Screen size in pixels

        // follow(): the camera only moves when the target leaves this box (half-size in world units, centred
        // on the camera), then catches up with exponential smoothing (halfLife seconds, 0 = snap)
        glm::vec2 deadzoneHalfSize{0.0f};
        float followHalfLife = 0.1f;

        // Optional level bounds: the view never shows outside them (a level smaller than the view is centred)
        bool clampToBounds = false;
        Rect2 bounds;

        // Rounds the final view offset to whole screen pixels (no shimmering pixel art)
        bool pixelPerfect = false;

        glm::vec2 worldToScreen(const glm::vec2& world) const;
        glm::vec2 screenToWorld(const glm::vec2& screen) const;
        // World-space box around everything visible (for culling)
        Rect2 visibleBounds() const;

        // Moves towards target, respecting the deadzone, smoothing and bounds
        void follow(const glm::vec2& target, float dt);
        // Applies the bounds clamp to `position` right now
        void applyBounds();

        // Starts a shake: offset up to `intensity` world units that fades out over `duration` seconds.
        // Smooth noise from `seed`, so the same seed gives the same shake.
        void shake(float intensity, float duration, std::uint32_t seed = 1u);
        // Advances the shake
        void update(float dt);
        glm::vec2 shakeOffset() const { return m_shakeOffset; }
        bool shaking() const { return m_shakeRemaining > 0.0f; }

        // The centre actually used for drawing: position + shake, snapped if pixelPerfect
        glm::vec2 viewCenter() const;

    private:
        glm::vec2 m_shakeOffset{0.0f};
        float m_shakeIntensity = 0.0f;
        float m_shakeDuration = 0.0f;
        float m_shakeRemaining = 0.0f;
        float m_shakeTime = 0.0f;
        std::uint32_t m_shakeSeed = 1u;
    };

} // namespace mge
