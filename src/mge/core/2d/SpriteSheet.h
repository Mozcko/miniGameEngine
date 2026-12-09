#pragma once

#include <mge/core/math/Geometry.h>

#include <glm/glm.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Sprite sheets and frame animation (#216), headless: which rectangle of an image each frame is, and which
// frame an animation shows at a given time. Drawing uses the frame's UVs with Batch2D::sprite().
namespace mge {

    struct SpriteFrame {
        glm::ivec2 position{0}; // Top-left corner in the image, in pixels (y down, like image editors)
        glm::ivec2 size{0};
        glm::vec2 pivot{0.5f}; // 0..1 inside the frame, (0, 0) = top-left
        float duration = 0.1f; // Seconds, used when an animation gives none
    };

    enum class AnimationMode {
        Loop,
        Once,    // Stops on the last frame
        PingPong // 0 1 2 1 0 1 2…
    };

    struct SpriteAnimation {
        std::string name;
        std::vector<int> frames;      // Frame indices in the sheet
        std::vector<float> durations; // Seconds per step; empty → each frame's own duration
        AnimationMode mode = AnimationMode::Loop;
    };

    class SpriteSheet {
    public:
        SpriteSheet() = default;
        explicit SpriteSheet(glm::ivec2 imageSize) : m_imageSize(imageSize) {}

        // Uniform grid, row by row from the top-left. count < 0 → every whole cell that fits.
        static SpriteSheet grid(glm::ivec2 imageSize, glm::ivec2 cellSize, int count = -1,
                                glm::ivec2 margin = {}, glm::ivec2 spacing = {});

        glm::ivec2 imageSize() const { return m_imageSize; }
        int addFrame(const SpriteFrame& frame, const std::string& name = {});
        int frameCount() const { return static_cast<int>(m_frames.size()); }
        const SpriteFrame& frame(int index) const { return m_frames[static_cast<std::size_t>(index)]; }
        int frameIndex(std::string_view name) const; // -1 if unknown
        UvRect uv(int index) const;

        void addAnimation(SpriteAnimation animation);
        const SpriteAnimation* animation(std::string_view name) const; // nullptr if unknown
        const std::map<std::string, SpriteAnimation, std::less<>>& animations() const { return m_animations; }

    private:
        glm::ivec2 m_imageSize{0};
        std::vector<SpriteFrame> m_frames;
        std::map<std::string, int, std::less<>> m_frameNames;
        std::map<std::string, SpriteAnimation, std::less<>> m_animations;
    };

    // Aseprite "Export Sprite Sheet" JSON (array or hash frames; frame tags → animations with forward,
    // reverse and ping-pong directions). Returns nothing on malformed input (reason in *error).
    std::optional<SpriteSheet> parseAsepriteJson(std::string_view text, std::string* error = nullptr);

    // Plays SpriteAnimations: update(dt) on the game tick, frame() for drawing
    class SpriteAnimator {
    public:
        // Starts `animation` (nullptr stops). Playing the current animation again keeps its time unless
        // restart is set, so it can be called every frame.
        void play(const SpriteAnimation* animation, bool restart = false);
        void update(float dt);

        const SpriteAnimation* current() const { return m_animation; }
        int frame() const;                           // Sheet frame index, -1 when nothing plays
        int step() const { return m_step; }          // Position in the animation's frame list
        bool finished() const { return m_finished; } // A Once animation played its last frame to the end
        float speed = 1.0f;
        // Frame durations come from here when the animation has none (optional; else 0.1 s)
        const SpriteSheet* sheet = nullptr;

    private:
        float stepDuration(int step) const;

        const SpriteAnimation* m_animation = nullptr;
        int m_step = 0;
        float m_time = 0.0f; // Into the current step
        int m_direction = 1;
        bool m_finished = false;
    };

} // namespace mge
