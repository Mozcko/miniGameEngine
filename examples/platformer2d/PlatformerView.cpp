#include <examples/platformer2d/PlatformerView.h>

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

    void drawScene(mge::Renderer2D& ui, const Platformer& game, int levelNumber) {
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
        ui.rect({0.0f, 0.0f}, view, palette.sky);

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
        ui.rect({0.0f, 0.0f}, {view.x, 22.0f}, {0.0f, 0.0f, 0.0f, 0.45f});
        ui.text({8.0f, 7.0f},
                "Level " + std::to_string(levelNumber) + " (" + level.biome + ")   coins " +
                    std::to_string(game.coins()) + "   deaths " + std::to_string(game.deaths()),
                {1.0f, 1.0f, 1.0f, 1.0f});
        ui.text({8.0f, view.y - 14.0f}, "A/D move  Space jump  1-4 level  S sounds  F1 performance",
                {0.0f, 0.0f, 0.0f, 0.7f});
    }
}
