#include <mge/graphics/TilemapDraw.h>

#include <algorithm>

namespace mge {

    namespace {
        constexpr float kHalfPi = 1.57079632679f;
    } // namespace

    int drawTilemapLayer(Batch2D& batch, const Tilemap& map, int layerIndex,
                         const std::vector<const Texture2D*>& textures, const Camera2D& camera,
                         const TilemapDrawOptions& options) {
        if (layerIndex < 0 || layerIndex >= map.layerCount()) {
            return 0;
        }
        const TileLayer& layer = map.layer(layerIndex);
        if (!layer.visible || layer.opacity <= 0.0f) {
            return 0;
        }
        // Parallax: a layer with factor p moves p times as fast as the camera
        const glm::vec2 shift = layer.offset + camera.viewCenter() * (glm::vec2(1.0f) - layer.parallax);

        // Visible area in map space, grown by the largest tile so bottom-aligned big tiles are not culled
        glm::vec2 biggest(map.tileSize());
        for (const Tileset& ts : map.tilesets) biggest = glm::max(biggest, glm::vec2(ts.tileSize));
        Rect2 area = camera.visibleBounds();
        area.min -= shift + biggest;
        area.max -= shift - biggest;
        glm::ivec2 lo;
        glm::ivec2 hi;
        map.visibleRange(area, lo, hi);

        glm::vec4 tint = options.tint;
        tint.a *= layer.opacity;
        const glm::vec2 cell(map.tileSize());
        int drawn = 0;
        for (int y = lo.y; y <= hi.y; ++y) {
            for (int x = lo.x; x <= hi.x; ++x) {
                const TileId raw = map.get(layerIndex, {x, y});
                if ((raw & kTileIdMask) == 0) continue;
                const TileId id = map.animatedTile(raw, options.time);
                const Tileset* ts = map.tilesetFor(id);
                if (!ts) continue;
                const auto tsIndex = static_cast<std::size_t>(ts - map.tilesets.data());
                if (tsIndex >= textures.size()) continue;

                const glm::ivec4 rect = ts->tileRect(static_cast<int>((id & kTileIdMask) - ts->firstId));
                const glm::vec2 image = glm::max(glm::vec2(ts->imageSize), glm::vec2(1.0f));
                const glm::vec2 size(rect.z, rect.w);
                const glm::vec2 origin = map.tileOrigin({x, y}) + shift + glm::vec2(0.0f, cell.y - size.y);

                SpriteDraw draw;
                draw.position = camera.worldToScreen(origin + size * 0.5f);
                draw.size = size;
                draw.scale = glm::vec2(camera.zoom);
                draw.rotation = camera.rotation;
                draw.uvMin = {static_cast<float>(rect.x) / image.x,
                              1.0f - static_cast<float>(rect.y + rect.w) / image.y};
                draw.uvMax = {static_cast<float>(rect.x + rect.z) / image.x,
                              1.0f - static_cast<float>(rect.y) / image.y};
                const bool flipX = (id & kTileFlipX) != 0;
                const bool flipY = (id & kTileFlipY) != 0;
                if ((id & kTileFlipDiagonal) != 0) {
                    // Transpose = rotate 90° clockwise, then mirror vertically in tile space
                    draw.rotation += kHalfPi;
                    draw.flipX = flipY;
                    draw.flipY = !flipX;
                } else {
                    draw.flipX = flipX;
                    draw.flipY = flipY;
                }
                draw.tint = tint;
                draw.nearest = options.nearest;
                if (options.normalMaps && tsIndex < options.normalMaps->size())
                    draw.normalMap = (*options.normalMaps)[tsIndex];
                batch.sprite(textures[tsIndex], draw);
                ++drawn;
            }
        }
        return drawn;
    }

    int drawTilemap(Batch2D& batch, const Tilemap& map, const std::vector<const Texture2D*>& textures,
                    const Camera2D& camera, const TilemapDrawOptions& options) {
        int drawn = 0;
        for (int i = 0; i < map.layerCount(); ++i) {
            drawn += drawTilemapLayer(batch, map, i, textures, camera, options);
        }
        return drawn;
    }

    void drawSpriteFrame(Batch2D& batch, const Texture2D* texture, const SpriteSheet& sheet, int frame,
                         const glm::vec2& world, const Camera2D& camera, SpriteDraw base) {
        if (frame < 0 || frame >= sheet.frameCount()) {
            return;
        }
        const SpriteFrame& f = sheet.frame(frame);
        const UvRect uv = sheet.uv(frame);
        base.position = camera.worldToScreen(world);
        base.size = glm::vec2(f.size);
        base.pivot = f.pivot;
        base.uvMin = uv.min;
        base.uvMax = uv.max;
        base.scale *= camera.zoom;
        base.rotation += camera.rotation;
        batch.sprite(texture, base);
    }

} // namespace mge
