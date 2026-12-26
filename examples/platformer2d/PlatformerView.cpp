#include <examples/platformer2d/PlatformerView.h>

#include <mge/procgen/TextureGen.h>

#include <algorithm>
#include <cmath>

namespace platformer {

    Palette paletteFor(const std::string& biome) {
        if (biome == "SAND")
            return {{0.98f, 0.85f, 0.6f, 1},
                    {0.93f, 0.8f, 0.45f, 1},
                    {0.8f, 0.62f, 0.35f, 1},
                    {0.55f, 0.4f, 0.25f, 1}};
        if (biome == "RED_SAND")
            return {{0.95f, 0.65f, 0.5f, 1},
                    {0.85f, 0.4f, 0.25f, 1},
                    {0.6f, 0.28f, 0.18f, 1},
                    {0.45f, 0.3f, 0.2f, 1}};
        if (biome == "ICE")
            return {{0.75f, 0.88f, 1.0f, 1},
                    {0.85f, 0.95f, 1.0f, 1},
                    {0.5f, 0.65f, 0.85f, 1},
                    {0.4f, 0.5f, 0.65f, 1}};
        return {
            {0.5f, 0.75f, 1.0f, 1}, {0.3f, 0.75f, 0.3f, 1}, {0.5f, 0.33f, 0.2f, 1}, {0.55f, 0.38f, 0.22f, 1}};
    }

    float viewScale(const Level& level, std::uint32_t framebufferHeight) {
        const float levelHeight = float(level.height + 2) * float(kTilePixels);
        return std::max(1.0f, std::floor(float(framebufferHeight) / levelHeight));
    }

    namespace {
        constexpr float kTile = float(kTilePixels);

        void drawTile(mge::Renderer2D& ui, Tile tile, const glm::vec2& p, const Palette& palette) {
            switch (tile) {
            case Tile::Ground:
                ui.rect(p, {kTile, kTile}, palette.dirt);
                ui.rect(p, {kTile, 8.0f}, palette.ground);
                break;
            case Tile::Dirt:
                ui.rect(p, {kTile, kTile}, palette.dirt * glm::vec4(0.85f, 0.85f, 0.85f, 1));
                break;
            case Tile::BridgeLeft:
            case Tile::Bridge:
            case Tile::BridgeRight:
                ui.rect(p, {kTile, 10.0f}, palette.bridge);
                if (tile != Tile::Bridge) ui.rect(p + glm::vec2(12.0f, 10.0f), {8.0f, 22.0f}, palette.bridge);
                break;
            case Tile::Pillar: ui.rect(p + glm::vec2(4.0f, 0.0f), {24.0f, kTile}, palette.bridge); break;
            case Tile::Ice:
                ui.rect(p, {kTile, kTile}, {0.65f, 0.85f, 0.98f, 1.0f});
                ui.line(p + glm::vec2(6.0f, 24.0f), p + glm::vec2(24.0f, 6.0f), {1, 1, 1, 0.8f}, 2.0f);
                break;
            case Tile::Snow:
                ui.rect(p, {kTile, kTile}, palette.dirt);
                ui.rect(p, {kTile, 10.0f}, {0.97f, 0.98f, 1.0f, 1.0f});
                break;
            case Tile::SnowDirt: ui.rect(p, {kTile, kTile}, palette.dirt); break;
            case Tile::Water:
                ui.rect(p + glm::vec2(0.0f, 6.0f), {kTile, kTile - 6.0f}, {0.15f, 0.45f, 0.9f, 0.75f});
                break;
            case Tile::Empty: break;
            }
        }
    }

    namespace {
        constexpr int kWallPixels = 128;

        // Stones of a wall, darker than what is in front of it; or how far they stand out
        mge::Image wallImage(bool heights) {
            mge::Image image(kWallPixels, kWallPixels);
            const mge::texgen::Rect all{0, 0, kWallPixels, kWallPixels};
            const mge::texgen::Palette stone =
                heights ? mge::texgen::Palette({0.6f, 0.6f, 0.6f, 1}, {1, 1, 1, 1})
                        : mge::texgen::Palette({0.36f, 0.35f, 0.4f, 1}, {0.46f, 0.44f, 0.47f, 1});
            const glm::vec4 joint = heights ? glm::vec4(0, 0, 0, 1) : glm::vec4(0.26f, 0.25f, 0.29f, 1);
            mge::texgen::bricks(image, all, stone, joint, 8, 4, 2, 45);
            return image;
        }

        mge::Texture2D upload(mge::GpuDevice& device, const mge::Image& image) {
            return mge::Texture2D::fromPixels(device, image.width(), image.height(), image.data());
        }

        bool fullTile(Tile tile) {
            return tile == Tile::Ground || tile == Tile::Dirt || tile == Tile::Ice || tile == Tile::Snow ||
                   tile == Tile::SnowDirt;
        }

        void placeLights(NightLook& night, const Platformer& game, const mge::Camera2D& camera) {
            const Level& level = game.level();
            mge::Lighting2D& lighting = night.lighting;
            lighting.clear();
            lighting.ambient = {0.16f, 0.19f, 0.3f};
            lighting.depth = 12.0f;

            // They shine out of their own box, and stop the light of the others
            const auto castShadow = [&](const glm::vec2& center, const glm::vec2& size) {
                const glm::vec2 corners[4] = {center - size, center + glm::vec2(size.x, -size.y),
                                              center + size, center + glm::vec2(-size.x, size.y)};
                lighting.addOccluder(corners, 4);
            };
            const glm::vec2 half = Platformer::kPlayerSize * kTile * 0.5f;
            const glm::vec2 player = game.playerPosition() * kTile + half;
            mge::Light2D lamp;
            lamp.range = 260.0f;
            lamp.intensity =
                1.2f + 0.06f * std::sin(night.time * 11.0f) + 0.04f * std::sin(night.time * 17.3f);
            lighting.add(lamp, player - glm::vec2(0.0f, 8.0f));
            castShadow(player, half);

            const mge::Rect2 seen = camera.visibleBounds();
            const float reach = lamp.range;
            const auto close = [&](const glm::vec2& p) {
                return p.x > seen.min.x - reach && p.x < seen.max.x + reach;
            };
            for (std::size_t i = 0; i < level.items.size(); i++) {
                const glm::vec2 at = (glm::vec2(level.items[i].cell) + 0.5f) * kTile;
                if (game.collected(i) || !close(at)) continue;
                mge::Light2D glow;
                const bool coin = level.items[i].kind == ItemKind::Coin;
                glow.color = coin ? glm::vec3(1.0f, 0.75f, 0.2f) : glm::vec3(0.9f, 0.3f, 1.0f);
                glow.range = coin ? 90.0f : 140.0f;
                glow.height = 30.0f;
                lighting.add(glow, at);
                castShadow(at, {10.0f, 10.0f});
            }
            for (const glm::ivec2& cell : level.enemies) {
                const glm::vec2 at = (glm::vec2(cell) + glm::vec2(0.5f, 0.6f)) * kTile;
                if (!close(at)) continue;
                mge::Light2D eyes;
                eyes.color = {1.0f, 0.15f, 0.1f};
                eyes.range = 110.0f;
                eyes.height = 25.0f;
                lighting.add(eyes, at);
                castShadow(at + glm::vec2(0.0f, 1.8f), {11.0f, 11.0f});
            }
            // The moon, from the left
            mge::Light2D moon;
            moon.color = {0.45f, 0.6f, 1.0f};
            moon.intensity = 0.8f;
            moon.range = 900.0f;
            moon.height = 250.0f;
            moon.softness = 10.0f;
            lighting.add(moon, {camera.position.x - 350.0f, seen.min.y - 60.0f});

            const auto from = glm::ivec2(glm::floor((seen.min - reach) / kTile));
            const auto to = glm::ivec2(glm::floor((seen.max + reach) / kTile));
            lighting.addTiles(from, to, glm::vec2(kTile),
                              [&](const glm::ivec2& t) { return fullTile(level.at(t.x, t.y)); });
            for (int y = std::max(from.y, 0); y <= std::min(to.y, level.height - 1); y++)
                for (int x = std::max(from.x, 0); x <= std::min(to.x, level.width - 1); x++) {
                    const Tile tile = level.at(x, y);
                    if (tile != Tile::Bridge && tile != Tile::BridgeLeft && tile != Tile::BridgeRight)
                        continue;
                    const glm::vec2 p = glm::vec2(float(x), float(y)) * kTile;
                    const glm::vec2 plank[4] = {p, p + glm::vec2(kTile, 0), p + glm::vec2(kTile, 10),
                                                p + glm::vec2(0, 10)};
                    lighting.addOccluder(plank, 4);
                }
        }
    } // namespace

    NightLook::NightLook(mge::GpuDevice& device)
        : wall(upload(device, wallImage(false))),
          wallNormals(upload(device, mge::texgen::normalMap(wallImage(true), 2.5f))) {}

    mge::Camera2D sceneCamera(const Platformer& game, const glm::vec2& view) {
        const Level& level = game.level();
        const glm::vec2 levelSize = level.map.pixelSize();
        const float playerX = game.playerPosition().x * float(kTilePixels);
        mge::Camera2D camera;
        camera.viewport = view;
        camera.position.x =
            std::clamp(playerX, view.x * 0.5f, std::max(view.x * 0.5f, levelSize.x - view.x * 0.5f));
        camera.position.y = std::round(levelSize.y * 0.5f);
        return camera;
    }

    void drawScene(mge::Renderer2D& ui, const Platformer& game, int levelNumber, NightLook* night) {
        const Level& level = game.level();
        const Palette palette = paletteFor(level.biome);
        const glm::vec2 view = ui.size();
        const mge::Camera2D camera = sceneCamera(game, view);
        // World pixels → screen, snapped to whole pixels (crisp edges)
        const auto toScreen = [&](const glm::vec2& cell) {
            return glm::round(camera.worldToScreen(cell * kTile));
        };

        // The player is emitted first; its layer still puts it in front of the terrain and items
        ui.setLayer(kLayerPlayer);
        const glm::vec2 size = Platformer::kPlayerSize * kTile;
        ui.rect(toScreen(game.playerPosition()), size, {0.15f, 0.35f, 0.95f, 1.0f});
        ui.rectOutline(toScreen(game.playerPosition()), size, {0.05f, 0.1f, 0.3f, 1.0f}, 2.0f);

        ui.setLayer(kLayerSky);
        if (night) {
            placeLights(*night, game, camera);
            ui.setLighting(night->lighting, camera);
            constexpr float kWall = float(kWallPixels);
            const glm::vec2 seen = camera.screenToWorld({0.0f, 0.0f});
            const glm::vec2 start = camera.worldToScreen(glm::floor(seen / kWall) * kWall);
            mge::SpriteDraw stones;
            stones.size = glm::vec2(kWall);
            stones.pivot = glm::vec2(0.0f);
            stones.nearest = true;
            stones.normalMap = &night->wallNormals;
            for (float y = start.y; y < view.y; y += kWall)
                for (float x = start.x; x < view.x; x += kWall) {
                    stones.position = glm::round(glm::vec2(x, y));
                    ui.sprite(&night->wall, stones);
                }
        } else {
            ui.rect({0.0f, 0.0f}, view, palette.sky);
        }

        // Only the tiles the camera sees
        ui.setLayer(kLayerTerrain);
        glm::ivec2 first;
        glm::ivec2 last;
        level.map.visibleRange(camera.visibleBounds(), first, last);
        for (int y = first.y; y <= last.y; y++)
            for (int x = first.x; x <= last.x; x++)
                drawTile(ui, level.at(x, y), toScreen(glm::vec2(float(x), float(y))), palette);

        ui.setLayer(kLayerItems);
        for (std::size_t i = 0; i < level.items.size(); i++) {
            if (game.collected(i)) continue;
            const glm::vec2 p = toScreen(glm::vec2(level.items[i].cell));
            const bool coin = level.items[i].kind == ItemKind::Coin;
            ui.rect(p + glm::vec2(6.0f), {20.0f, 20.0f},
                    coin ? glm::vec4(1.0f, 0.85f, 0.1f, 1.0f) : glm::vec4(0.9f, 0.3f, 0.9f, 1.0f));
            ui.rectOutline(p + glm::vec2(6.0f), {20.0f, 20.0f}, {0.4f, 0.25f, 0.0f, 1.0f}, 2.0f);
            ui.text(p + glm::vec2(12.0f), coin ? "?" : "!", {0.3f, 0.15f, 0.0f, 1.0f});
        }
        for (const glm::ivec2& cell : level.enemies) {
            const glm::vec2 p = toScreen(glm::vec2(cell));
            ui.rect(p + glm::vec2(5.0f, 10.0f), {22.0f, 22.0f}, {0.85f, 0.15f, 0.15f, 1.0f});
            ui.rect(p + glm::vec2(9.0f, 15.0f), {4.0f, 4.0f}, {1, 1, 1, 1});
            ui.rect(p + glm::vec2(19.0f, 15.0f), {4.0f, 4.0f}, {1, 1, 1, 1});
        }

        // HUD (layer 0: also the layer the caller keeps drawing on)
        ui.setLayer(kLayerHud);
        ui.setLit(false);
        ui.rect({0.0f, 0.0f}, {view.x, 22.0f}, {0.0f, 0.0f, 0.0f, 0.45f});
        ui.text({8.0f, 7.0f},
                "Level " + std::to_string(levelNumber) + " (" + level.biome + ")   coins " +
                    std::to_string(game.coins()) + "   deaths " + std::to_string(game.deaths()),
                {1.0f, 1.0f, 1.0f, 1.0f});
        ui.text({8.0f, view.y - 14.0f}, "A/D move  Space jump  1-4 level  L lights  S sounds  F1 performance",
                night ? glm::vec4(1.0f, 1.0f, 1.0f, 0.7f) : glm::vec4(0.0f, 0.0f, 0.0f, 0.7f));
    }
}
