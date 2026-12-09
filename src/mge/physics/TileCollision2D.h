#pragma once

#include <mge/core/Camera2D.h> // Rect2
#include <mge/core/ecs/Entity.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <optional>

// 2D tile collision (#217), headless: solid tiles, one-way platforms, slopes and ladders, swept box movement
// that never tunnels, and raycasts. World units with y down (as Tilemap and Renderer2D); tiles are
// `tileSize` world units, tile (x, y) covers [x, x+1) × [y, y+1) in tile units.
namespace mge {

    class Tilemap;

    enum class TileCollision : std::uint8_t {
        Empty,
        Solid,  // Blocks from every side
        OneWay, // Floor from above only; jump through from below, drop through with dropThrough
        Slope,  // Floor whose height goes from leftHeight to rightHeight (passable from below and the sides)
        Ladder, // No collision; the top of a ladder (no ladder above) is a one-way floor
    };

    struct TileShape {
        TileCollision kind = TileCollision::Empty;
        float leftHeight = 0.0f;  // Slopes: surface height above the tile bottom at the left edge, 0..1
        float rightHeight = 0.0f; // ... and at the right edge

        static constexpr TileShape empty() { return {}; }
        static constexpr TileShape solid() { return {TileCollision::Solid, 1.0f, 1.0f}; }
        static constexpr TileShape oneWay() { return {TileCollision::OneWay, 1.0f, 1.0f}; }
        static constexpr TileShape ladder() { return {TileCollision::Ladder, 0.0f, 0.0f}; }
        static constexpr TileShape slope(float left, float right) {
            return {TileCollision::Slope, left, right};
        }
        // 45°: one tile rising to the right / falling to the right
        static constexpr TileShape slopeUp45() { return slope(0.0f, 1.0f); }
        static constexpr TileShape slopeDown45() { return slope(1.0f, 0.0f); }
        // Shallow 1:2 slopes (≈26.6°, the usual "22.5°" tiles) span two tiles: low half, then high half
        static constexpr TileShape slopeUpShallowLow() { return slope(0.0f, 0.5f); }
        static constexpr TileShape slopeUpShallowHigh() { return slope(0.5f, 1.0f); }
        static constexpr TileShape slopeDownShallowHigh() { return slope(1.0f, 0.5f); }
        static constexpr TileShape slopeDownShallowLow() { return slope(0.5f, 0.0f); }

        // Slope surface height above the tile bottom at fraction fx (0 = left edge, 1 = right edge)
        float heightAt(float fx) const { return leftHeight + (rightHeight - leftHeight) * fx; }
        bool operator==(const TileShape& o) const {
            return kind == o.kind && leftHeight == o.leftHeight && rightHeight == o.rightHeight;
        }
        bool operator!=(const TileShape& o) const { return !(*this == o); }
    };

    using TileShapeQuery = std::function<TileShape(const glm::ivec2& tile)>;

    struct TileCollisionMap {
        TileShapeQuery shape;     // Tile coordinates → shape (out of the map: whatever the game wants)
        glm::vec2 tileSize{1.0f}; // World units per tile
    };

    // Collision from a Tilemap layer (orthogonal): `shapeOf(tile id)` maps tile ids to shapes, tiles outside
    // the map are `outside`. The returned map references `map`; keep it alive.
    TileCollisionMap tileCollisionFromTilemap(const Tilemap& map, int layer,
                                              std::function<TileShape(std::uint32_t tileId)> shapeOf,
                                              TileShape outside = TileShape::empty());

    struct MoveOptions2D {
        bool grounded = false;   // Supported before the move: enables stepHeight and snapDistance
        float stepHeight = 0.0f; // Climb ledges up to this height while grounded (also the box corners
                                 // on slopes: use ≥ half the box width for 45°)
        float snapDistance =
            0.0f;                 // Stay on the ground when it drops by up to this much (walking down slopes)
        bool dropThrough = false; // Fall through one-way platforms and ladder tops
        float skin = 1e-4f;       // Gap kept from walls and floors (tile units)
    };

    struct MoveResult2D {
        Rect2 box;
        glm::vec2 moved{0.0f};
        bool hitLeft = false;
        bool hitRight = false;
        bool hitCeiling = false;
        bool grounded = false;               // Landed on (or stayed on) a floor
        bool onSlope = false;                // That floor is a slope (sampled under the box centre)
        glm::vec2 groundNormal{0.0f, -1.0f}; // y down: up is -y
        bool stepped = false;                // Lifted onto a ledge or a slope while moving sideways
        bool snapped = false;                // Pulled down onto the ground (snapDistance)
        Entity groundEntity = kNullEntity;   // Collider stood on (Collision2D movers; null on tiles)
    };

    // Moves the box by `delta` (x first, then y) and stops at walls, ceilings and floors without tunnelling,
    // however large the delta. Slopes are sampled under the box centre (its lower corners may overlap the
    // tiles next to a slope); boxes already overlapping a tile can move out of it.
    MoveResult2D moveBox2D(const Rect2& box, const glm::vec2& delta, const TileCollisionMap& map,
                           const MoveOptions2D& options = {});

    // Does the box overlap a solid tile?
    bool overlapsSolidTiles(const Rect2& box, const TileCollisionMap& map);
    // Does the box overlap a tile of this kind?
    bool overlapsTileKind(const Rect2& box, const TileCollisionMap& map, TileCollision kind);

    struct TileRayOptions {
        bool oneWay = true; // One-way platforms and ladder tops stop rays coming from above
        bool slopes = true; // Slope surfaces stop rays coming from above
    };

    struct TileRayHit {
        glm::ivec2 tile{0};
        glm::vec2 point{0.0f};
        glm::vec2 normal{0.0f}; // y down; (−direction) when the ray starts inside a solid tile
        float distance = 0.0f;
        TileShape shape;
    };

    // First tile hit along the ray (DDA, at most 4096 tiles). `direction` need not be normalised.
    std::optional<TileRayHit> raycastTiles(const TileCollisionMap& map, const glm::vec2& origin,
                                           const glm::vec2& direction, float maxDistance,
                                           const TileRayOptions& options = {});

} // namespace mge
