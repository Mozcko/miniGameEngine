#pragma once

#include <mge/core/Camera2D.h>
#include <mge/core/Json.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Tilemaps (#216), headless: layers of tile ids, chunked dirty tracking for edits at runtime, animated tiles,
// orthogonal / isometric / hexagonal projections, object layers, and a Tiled (.tmj JSON) importer. World
// units are pixels with y down (as in Tiled); Camera2D maps them to the screen. Drawing: drawTilemap()
// in mge_graphics.
namespace mge {

    // Tile ids follow Tiled's "gid": 0 = empty, the top three bits are flips
    using TileId = std::uint32_t;
    inline constexpr TileId kTileFlipX = 0x80000000u;
    inline constexpr TileId kTileFlipY = 0x40000000u;
    inline constexpr TileId kTileFlipDiagonal = 0x20000000u; // Swap x/y (with the flips: 90° rotations)
    inline constexpr TileId kTileFlags = kTileFlipX | kTileFlipY | kTileFlipDiagonal;
    inline constexpr TileId kTileIdMask = ~(kTileFlags | 0x10000000u); // Tiled's hex 120° bit is dropped too

    enum class TileProjection {
        Orthogonal,
        Isometric, // Diamond; tile (0, 0) at the top
        Hexagonal, // Pointy-top rows staggered (Tiled "hexagonal", stagger axis y)
    };

    struct TileLayer {
        std::string name;
        std::vector<TileId> tiles; // width × height, row-major from the top-left
        bool visible = true;
        float opacity = 1.0f;
        glm::vec2 offset{0.0f};   // Pixels
        glm::vec2 parallax{1.0f}; // 1 = moves with the map; < 1 = background
        json::Value properties;   // Object; Tiled custom properties by name
    };

    struct MapObject {
        int id = 0;
        std::string name;
        std::string type;         // Tiled "type"/"class"
        glm::vec2 position{0.0f}; // Pixels; top-left for rectangles, bottom-left for tile objects (Tiled)
        glm::vec2 size{0.0f};
        float rotation = 0.0f; // Degrees, clockwise
        TileId tile = 0;       // Tile objects (sprites placed in the editor)
        bool point = false;
        std::vector<glm::vec2> polygon; // Relative to position (polygons and polylines)
        json::Value properties;
    };

    struct ObjectLayer {
        std::string name;
        std::vector<MapObject> objects;
        bool visible = true;
        json::Value properties;
        const MapObject* find(std::string_view objectName) const;
    };

    struct TileAnimationFrame {
        TileId tile = 0; // Global id
        float duration = 0.1f;
    };

    struct Tileset {
        std::string name;
        TileId firstId = 1; // Global id of the first tile
        int tileCount = 0;
        int columns = 1;
        glm::ivec2 tileSize{0};
        glm::ivec2 imageSize{0};
        std::string image; // As written in the map (relative to it)
        int margin = 0;
        int spacing = 0;
        std::map<int, std::vector<TileAnimationFrame>> animations; // Local id → frames
        std::map<int, json::Value> tileProperties;                 // Local id → properties

        bool owns(TileId id) const {
            const TileId plain = id & kTileIdMask;
            return plain >= firstId && plain < firstId + static_cast<TileId>(tileCount);
        }
        // Pixel rectangle of a local tile id in the image (y down)
        glm::ivec4 tileRect(int localId) const;
    };

    class Tilemap {
    public:
        Tilemap() = default;
        Tilemap(glm::ivec2 size, glm::ivec2 tileSize, int chunkSize = 32);

        glm::ivec2 size() const { return m_size; }
        glm::ivec2 tileSize() const { return m_tileSize; }
        TileProjection projection = TileProjection::Orthogonal;
        int hexSideLength = 0;  // Hexagonal: length of the flat side, pixels (Tiled hexsidelength)
        bool staggerOdd = true; // Hexagonal: odd rows shifted right (Tiled staggerindex "odd")
        glm::vec4 backgroundColor{0.0f};
        json::Value properties;

        // Layers
        int addLayer(const std::string& name);
        int layerCount() const { return static_cast<int>(m_layers.size()); }
        int layerIndex(std::string_view name) const; // -1 if unknown
        TileLayer& layer(int index) { return m_layers[static_cast<std::size_t>(index)]; }
        const TileLayer& layer(int index) const { return m_layers[static_cast<std::size_t>(index)]; }

        bool inBounds(glm::ivec2 tile) const {
            return tile.x >= 0 && tile.y >= 0 && tile.x < m_size.x && tile.y < m_size.y;
        }
        TileId get(int layerIndex, glm::ivec2 tile) const; // 0 outside the map
        // Changes one tile and marks its chunk dirty (and the neighbouring chunk when on a chunk edge, so
        // autotiling there can update). Outside the map → ignored.
        void set(int layerIndex, glm::ivec2 tile, TileId id);
        void fill(int layerIndex, glm::ivec2 from, glm::ivec2 to, TileId id); // Inclusive rectangle

        // Chunks: the map split into chunkSize² blocks, for caching and redrawing only what changed
        int chunkSize() const { return m_chunkSize; }
        glm::ivec2 chunkCount() const { return m_chunks; }
        glm::ivec2 chunkOf(glm::ivec2 tile) const { return tile / m_chunkSize; }
        bool chunkDirty(glm::ivec2 chunk) const;
        std::vector<glm::ivec2> takeDirtyChunks(); // Row-major; clears the flags
        void markAllDirty();

        // Projection (pixels, y down). tileOrigin = top-left of the tile's bounding box.
        glm::vec2 tileOrigin(glm::ivec2 tile) const;
        glm::vec2 tileCenter(glm::ivec2 tile) const;
        glm::ivec2 worldToTile(const glm::vec2& world) const; // May be outside the map
        glm::vec2 pixelSize() const;                          // Bounding box of the whole map
        // Inclusive tile range whose bounding boxes may touch `area` (clamped; empty → max < min)
        void visibleRange(const Rect2& area, glm::ivec2& min, glm::ivec2& max) const;

        // Tilesets and animation
        std::vector<Tileset> tilesets;
        const Tileset* tilesetFor(TileId id) const; // nullptr for 0 / unknown ids
        // The tile shown `time` seconds in (animated tiles cycle; flip bits are kept)
        TileId animatedTile(TileId id, float time) const;
        const json::Value& tileProperties(TileId id) const; // Null if none

        std::vector<ObjectLayer> objectLayers;
        const ObjectLayer* objectLayer(std::string_view name) const;

    private:
        glm::ivec2 m_size{0};
        glm::ivec2 m_tileSize{0};
        int m_chunkSize = 32;
        glm::ivec2 m_chunks{0};
        std::vector<TileLayer> m_layers;
        std::vector<std::uint8_t> m_dirty;
    };

    // 4-neighbour autotile mask: bit 0 = up, 1 = right, 2 = down, 3 = left set when that neighbour
    // matches `same(id)` (outside the map counts as matching when edgesMatch). Index 16-tile "blob" sets.
    template <typename Same>
    int autotileMask4(const Tilemap& map, int layer, glm::ivec2 tile, Same same, bool edgesMatch = true) {
        static constexpr glm::ivec2 kDirs[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        int mask = 0;
        for (int i = 0; i < 4; ++i) {
            const glm::ivec2 n = tile + kDirs[i];
            const bool match = map.inBounds(n) ? same(map.get(layer, n)) : edgesMatch;
            mask |= match ? (1 << i) : 0;
        }
        return mask;
    }

    // Tiled JSON map (.tmj / .json): orthogonal, isometric and hexagonal (stagger axis y) maps; tile layers
    // with array or base64 (uncompressed) data, group layers (flattened), object layers, embedded tilesets
    // with animations and properties. External tilesets (.tsj) are kept by name only; infinite maps and
    // compressed layers are rejected (*error says why).
    std::optional<Tilemap> parseTiledJson(std::string_view text, std::string* error = nullptr);

} // namespace mge
