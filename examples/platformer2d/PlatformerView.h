#pragma once

#include <examples/platformer2d/Platformer.h>
#include <mge/core/2d/Lighting2D.h>
#include <mge/core/Camera2D.h>
#include <mge/graphics/Renderer2D.h>

#include <string>

#include <glm/glm.hpp>

namespace platformer {

    // Biome colors (#BIOME in the level file)
    struct Palette {
        glm::vec4 sky, ground, dirt, bridge;
    };
    Palette paletteFor(const std::string& biome);

    // Integer scale so the level (plus margin) fits vertically: crisp pixels
    float viewScale(const Level& level, std::uint32_t framebufferHeight);

    // Batch2D sort layers of the scene (#216): drawn back to front whatever order the code emits them in.
    // Negative, so whatever the caller adds after drawScene() on the default layer 0 (the F1 overlay) stays
    // on top; the HUD is layer 0 too, drawn first
    constexpr int kLayerSky = -4;
    constexpr int kLayerTerrain = -3;
    constexpr int kLayerItems = -2;
    constexpr int kLayerPlayer = -1;
    constexpr int kLayerHud = 0;

    // Camera (one world pixel = one logical pixel): follows the player along x without leaving the level;
    // the level is centred vertically. view = logical size of the screen
    mge::Camera2D sceneCamera(const Platformer& game, const glm::vec2& view);

    // What the lights need: a wall with a normal map, made in code
    class NightLook {
    public:
        explicit NightLook(mge::GpuDevice& device);

        float time = 0.0f; // Seconds, for the flames
        mge::Texture2D wall;
        mge::Texture2D wallNormals;
        mge::Lighting2D lighting;
    };

    // Draws the level, items, enemies, player, and HUD into ui (between begin and flush), using colored
    // rects and the embedded font: no textures. Only the tiles inside the camera are drawn
    // night: in front of a wall, with only the lights of the level (#529)
    void drawScene(mge::Renderer2D& ui, const Platformer& game, int levelNumber, NightLook* night = nullptr);
}
