#pragma once

#include <mge/gpu/GpuMesh.h>
#include <mge/procgen/Font.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    class Texture2D;

    // Rectangle in UI pixels: origin at top-left, y pointing down
    // One sprite for Batch2D::sprite (#233). Logical pixels, y down.
    struct SpriteDraw {
        glm::vec2 position{0.0f};    // Where the pivot lands
        glm::vec2 size{0.0f};        // Size before scaling
        glm::vec2 pivot{0.5f, 0.5f}; // 0..1 inside the sprite (0.5 = centre, (0, 0) = top-left)
        float rotation = 0.0f;       // Radians, clockwise on screen
        glm::vec2 scale{1.0f};
        bool flipX = false; // Mirror horizontally (e.g. the player facing left)
        bool flipY = false;
        glm::vec2 uvMin{0.0f}; // Texture2D convention, like image(): v up, (0, 0) = image bottom-left
        glm::vec2 uvMax{1.0f};
        glm::vec4 tint{1.0f};
        bool nearest = false;
        // For lights (#529): the same layout as the texture; x to its right, y to its top. nullptr: flat
        const Texture2D* normalMap = nullptr;
    };

    // A mesh cut from a picture, for Batch2D::triangles (#534): `points` on the screen, already in their
    // place
    struct TrianglesDraw {
        const glm::vec2* points = nullptr;
        const glm::vec2* uvs = nullptr; // As many as points; Texture2D convention, as in SpriteDraw
        const std::uint16_t* indices = nullptr;
        std::size_t indexCount = 0; // Three per triangle
        glm::vec4 tint{1.0f};
        bool nearest = false;
        const Texture2D* normalMap = nullptr; // As in SpriteDraw
    };

    struct Rect2D {
        glm::vec2 pos{0.0f};
        glm::vec2 size{0.0f};

        glm::vec2 max() const { return pos + size; }
        bool empty() const { return size.x <= 0.0f || size.y <= 0.0f; }
        // Intersection (empty if they do not overlap)
        Rect2D intersect(const Rect2D& other) const;
        bool operator==(const Rect2D& o) const { return pos == o.pos && size == o.size; }
    };

    // How a font with distances is drawn (#533). Font pixels
    struct TextDistances {
        float range = 0.0f; // Font::distanceRange(); 0: a picture like any other
        float grow = 0.0f;  // Its outline
        float soft = 0.0f;  // Its shadow

        bool operator==(const TextDistances& o) const {
            return range == o.range && grow == o.grow && soft == o.soft;
        }
    };

    // A span of vertices drawn with the same texture, filter, and clip rect (one draw call)
    struct Draw2DCommand {
        const Texture2D* texture = nullptr; // nullptr = white (color only)
        const Texture2D* normalMap = nullptr;
        bool nearest = true; // Unfiltered sampling (pixel art, 8x8 font)
        TextDistances text;
        std::optional<Rect2D> clip; // Empty = entire screen
        std::uint32_t firstVertex = 0;
        std::uint32_t vertexCount = 0;
    };

    // Immediate-mode 2D batch (#42), built on the CPU (testable without GPU). In logical UI pixels: origin
    // at top-left, y pointing down. Each primitive is loose triangles (6 vertices per quad); a new command
    // starts only when texture, filter, or clip changes. Untextured primitives (rect, line) do not break
    // the batch: they use UV kNoTexture and the shader outputs white, so hundreds of elements fit in one
    // or a few draw calls. Renderer2D adds the GPU layer.
    class Batch2D {
    public:
        // UV for untextured quads (ui.frag uses white)
        static constexpr float kNoTexture = -1.0f;

        void clear();

        void rect(const glm::vec2& pos, const glm::vec2& size, const glm::vec4& color);
        // Inward border of the rectangle
        void rectOutline(const glm::vec2& pos, const glm::vec2& size, const glm::vec4& color,
                         float thickness = 1.0f);
        void line(const glm::vec2& a, const glm::vec2& b, const glm::vec4& color, float thickness = 1.0f);
        // Filled convex polygon, with its corners in either order (#510)
        void polygon(const glm::vec2* corners, std::size_t count, const glm::vec4& color);
        // Filled circle, with as many sides as its size needs
        void circle(const glm::vec2& center, float radius, const glm::vec4& color);
        // uvMin/uvMax in Texture2D convention (v pointing up: (0, 0) = bottom-left of the image)
        void image(const Texture2D* texture, const glm::vec2& pos, const glm::vec2& size,
                   const glm::vec2& uvMin = glm::vec2(0.0f), const glm::vec2& uvMax = glm::vec2(1.0f),
                   const glm::vec4& tint = glm::vec4(1.0f), bool nearest = false);
        // Sprite with pivot, rotation, scale and flips (#233). Batches with every other quad of the same
        // texture and is clipped like image() (pushClip uses a GPU scissor, so rotated sprites are clipped
        // exactly).
        void sprite(const Texture2D* texture, const SpriteDraw& draw);
        // Any mesh, in the same batches as the sprites of its texture (drawRig2D uses it)
        void triangles(const Texture2D* texture, const TrianglesDraw& draw);
        // Text using font (its atlas already uploaded to atlasTexture). pos = top-left of the first line;
        // '\n' moves down a line. Returns the occupied size (like Font::measure)
        glm::vec2 text(const Font& font, const Texture2D* atlasTexture, const glm::vec2& pos,
                       std::string_view text, const glm::vec4& color, float scale = 1.0f,
                       const TextEffects& effects = {});

        // Clipping: anything outside is not drawn. Nested (intersection)
        void pushClip(const Rect2D& rect);
        void popClip();

        // Sort layers (#216): primitives added after setLayer(n) belong to layer n (default 0). sortLayers()
        // reorders the batch so lower layers draw first; within a layer the submission order is kept
        // (stable), so a game can emit sprites in any order and still get background → actors → HUD.
        // Renderer2D::flush calls it; it does nothing when every primitive is on one layer or the layers are
        // already in order.
        void setLayer(int layer) { m_layer = layer; }
        int layer() const { return m_layer; }
        void sortLayers();

        // With Renderer2D::setLighting (#529): whether what is added from here on is in that light (default)
        // or as bright as it is, like a HUD
        void setLit(bool lit) { m_lit = lit; }
        bool lit() const { return m_lit; }

        const std::vector<GpuVertex>& vertices() const { return m_vertices; }
        const std::vector<Draw2DCommand>& commands() const { return m_commands; }
        std::size_t quadCount() const { return m_vertices.size() / 6; }

    private:
        // What makes a new command
        struct Source {
            const Texture2D* texture = nullptr;
            const Texture2D* normalMap = nullptr;
            bool nearest = true;
            TextDistances text{};
        };
        // Axis-aligned quad (p0 top-left) and quad with 4 free corners. source = nullptr: untextured
        // (does not break the batch)
        void quad(const Source* source, const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& uv0,
                  const glm::vec2& uv1, const glm::vec4& color);
        void quadCorners(const Source* source, const glm::vec2 corners[4], const glm::vec2 uvs[4],
                         const glm::vec4& color);
        // Starts the next six vertices; nullptr: all of it is clipped away
        Draw2DCommand* beginPrimitive(const Source* source);
        Draw2DCommand& commandFor(const Source* source, const std::optional<Rect2D>& clip);
        glm::vec2 textLayer(const Font& font, const Source& source, const glm::vec2& pos,
                            std::string_view text, const glm::vec4& color, float scale);

        // Per quad: its layer, command and whether it samples the texture (rebuilds the batch when sorting)
        struct QuadInfo {
            int layer = 0;
            std::uint32_t command = 0;
            bool textured = false;
        };

        std::vector<GpuVertex> m_vertices;
        std::vector<Draw2DCommand> m_commands;
        std::vector<Rect2D> m_clipStack;
        std::vector<QuadInfo> m_quads;
        int m_layer = 0;
        bool m_lit = true;
        bool m_layersSorted = true; // Layers never decrease along m_quads
    };
}
