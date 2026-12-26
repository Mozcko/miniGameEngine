#pragma once

#include <mge/core/2d/SpriteSheet.h>
#include <mge/core/2d/Tilemap.h>
#include <mge/core/Camera2D.h>
#include <mge/graphics/Batch2D.h>

#include <vector>

// Draws tilemaps and sprite-sheet frames through a Camera2D into a Batch2D / Renderer2D (#216). Only tiles
// inside the camera's view are emitted, so large maps cost what is on screen.
namespace mge {

    class Texture2D;

    struct TilemapDrawOptions {
        float time = 0.0f;    // Seconds, for animated tiles
        glm::vec4 tint{1.0f}; // Multiplied with each layer's opacity
        bool nearest = true;  // Pixel art
        // For lights (#529): normalMaps[i] goes with textures[i]; nullptr or missing = flat
        const std::vector<const Texture2D*>* normalMaps = nullptr;
    };

    // textures[i] is the image of map.tilesets[i] (tilesets without one are skipped). Returns the number of
    // tiles drawn. Tiles larger than the map grid are bottom-aligned in their cell (as in Tiled); flip and
    // diagonal bits rotate/mirror the tile (diagonal flips assume square tiles).
    int drawTilemapLayer(Batch2D& batch, const Tilemap& map, int layer,
                         const std::vector<const Texture2D*>& textures, const Camera2D& camera,
                         const TilemapDrawOptions& options = {});
    // Every visible layer, in order
    int drawTilemap(Batch2D& batch, const Tilemap& map, const std::vector<const Texture2D*>& textures,
                    const Camera2D& camera, const TilemapDrawOptions& options = {});

    // One frame of a sheet at a world position (the frame's pivot lands there), through the camera.
    // `base` supplies rotation, scale, flips and tint; its position/size/uv/pivot are replaced.
    void drawSpriteFrame(Batch2D& batch, const Texture2D* texture, const SpriteSheet& sheet, int frame,
                         const glm::vec2& world, const Camera2D& camera, SpriteDraw base = {});

} // namespace mge
