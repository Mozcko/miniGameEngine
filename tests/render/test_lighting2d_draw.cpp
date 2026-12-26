// Renderer2D::setLighting (#529) against Lighting2D::lightAt
#include "../gpu/GpuTestContext.h"

#include <doctest/doctest.h>
#include <mge/core/2d/Lighting2D.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/TilemapDraw.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kWidth = 160;
    constexpr std::uint32_t kHeight = 120;

    std::vector<std::uint8_t> draw(GpuDevice& device, Renderer2D& renderer, float scale,
                                   const std::function<void()>& add) {
        GpuTexture target = device.createRenderTarget(kWidth, kHeight);
        CommandBuffer cmd = device.acquireCommandBuffer();
        {
            ColorTarget clear;
            clear.texture = target.get();
            clear.clearColor = {0.0f, 0.0f, 0.0f, 1.0f};
            RenderPass pass = cmd.beginRenderPass(clear);
        }
        renderer.begin(kWidth, kHeight, scale);
        add();
        renderer.flush(cmd, target.get());
        REQUIRE(cmd.submitAndWait());
        return device.downloadTexture(target, kWidth, kHeight);
    }

    glm::vec3 pixel(const std::vector<std::uint8_t>& image, std::uint32_t x, std::uint32_t y) {
        const std::uint8_t* p = &image[(std::size_t(y) * kWidth + x) * 4];
        return glm::vec3(p[0], p[1], p[2]) / 255.0f;
    }

    float greatest(const glm::vec3& v) {
        return std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
    }

    // Three lights and some shapes in a world of 320 x 240
    void furnish(Lighting2D& lighting) {
        lighting.ambient = {0.05f, 0.1f, 0.15f};
        Light2D light;
        light.intensity = 0.7f;
        light.range = 130.0f;
        lighting.add(light, {90.0f, 90.0f});
        light.color = {0.2f, 0.4f, 1.0f};
        light.height = 20.0f;
        light.softness = 12.0f;
        lighting.add(light, {230.0f, 150.0f});
        light.color = {0.3f, 1.0f, 0.3f};
        light.height = 0.0f;
        light.innerAngle = 15.0f;
        light.outerAngle = 35.0f;
        lighting.add(light, {40.0f, 200.0f}, -0.7f);
        const Occluder2D ball = Occluder2D::circle(14.0f);
        for (const glm::vec2& center : {glm::vec2(150.0f, 110.0f), glm::vec2(80.0f, 160.0f)}) {
            std::vector<glm::vec2> points = ball.points;
            for (glm::vec2& p : points) p += center;
            lighting.addOccluder(points.data(), points.size());
        }
    }
} // namespace

TEST_CASE("Render: 2D lights and shadows, through a camera that is turned (#529)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Renderer2D renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    Lighting2D lighting;
    furnish(lighting);

    for (const float scale : {1.0f, 2.0f}) {
        for (const float rotation : {0.0f, 0.5f}) {
            CAPTURE(scale);
            CAPTURE(rotation);
            Camera2D camera;
            camera.viewport = glm::vec2(kWidth, kHeight) / scale;
            camera.position = {150.0f, 125.0f};
            camera.zoom = 0.6f / scale;
            camera.rotation = rotation;
            const auto image = draw(device, renderer, scale, [&] {
                renderer.setLighting(lighting, camera);
                renderer.rect({}, renderer.size(), {1.0f, 0.8f, 0.9f, 1.0f});
            });
            float sum = 0.0f;
            int wrong = 0;
            float least = 1.0f;
            float most = 0.0f;
            for (std::uint32_t y = 0; y < kHeight; ++y)
                for (std::uint32_t x = 0; x < kWidth; ++x) {
                    const glm::vec2 world = camera.screenToWorld((glm::vec2(x, y) + 0.5f) / scale);
                    const glm::vec3 light = lighting.lightAt(world) * glm::vec3(1.0f, 0.8f, 0.9f);
                    const float error = greatest(pixel(image, x, y) - glm::min(light, glm::vec3(1.0f)));
                    sum += error;
                    wrong += error > 0.02f ? 1 : 0; // At the edges of hard shadows
                    least = std::min(least, light.x);
                    most = std::max(most, light.x);
                }
            CHECK(sum / float(kWidth * kHeight) < 0.003f);
            CHECK(wrong < 20);
            CHECK(least < 0.06f); // There are shadows
            CHECK(most > 0.5f);
        }
    }

    // Only for that frame, and not for what isn't lit
    const auto plain =
        draw(device, renderer, 1.0f, [&] { renderer.rect({}, renderer.size(), {0.4f, 0.8f, 0.2f, 1.0f}); });
    CHECK(greatest(pixel(plain, 80, 60) - glm::vec3(0.4f, 0.8f, 0.2f)) < 0.005f);
    lighting.clear();
    lighting.ambient = glm::vec3(0.5f);
    const auto half = draw(device, renderer, 1.0f, [&] {
        renderer.setLighting(lighting, {});
        renderer.rect({}, renderer.size(), {0.4f, 0.8f, 0.2f, 1.0f});
        renderer.setLit(false);
        renderer.rect({}, {40.0f, 40.0f}, {0.4f, 0.8f, 0.2f, 1.0f});
    });
    CHECK(greatest(pixel(half, 20, 20) - glm::vec3(0.4f, 0.8f, 0.2f)) < 0.005f);
    CHECK(greatest(pixel(half, 80, 60) - glm::vec3(0.2f, 0.4f, 0.1f)) < 0.005f);
}

TEST_CASE("Render: normal maps turn and flip with their sprites (#529)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Renderer2D renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    const std::uint8_t white[4] = {255, 255, 255, 255};
    const Texture2D texture = Texture2D::fromPixels(device, 1, 1, white);
    // Towards the right and the top of the picture
    const glm::vec3 slope = glm::normalize(glm::vec3(0.6f, 0.3f, 0.7f));
    const glm::vec3 bytes = glm::round((slope * 0.5f + 0.5f) * 255.0f);
    const std::uint8_t encoded[4] = {std::uint8_t(bytes.x), std::uint8_t(bytes.y), std::uint8_t(bytes.z),
                                     255};
    const Texture2D normals = Texture2D::fromPixels(device, 1, 1, encoded);
    const glm::vec3 n = glm::normalize(bytes / 255.0f * 2.0f - 1.0f);

    Lighting2D lighting;
    lighting.ambient = glm::vec3(0.1f);
    Light2D light;
    light.color = glm::vec3(0.8f);
    light.range = 300.0f;
    light.height = 30.0f;
    lighting.add(light, {70.0f, 50.0f});

    for (const float turned : {0.0f, 0.4f})
        for (int flips = 0; flips < 4; ++flips)
            for (const float rotation : {0.0f, 1.1f, 3.0f}) {
                CAPTURE(turned);
                CAPTURE(flips);
                CAPTURE(rotation);
                Camera2D camera;
                camera.viewport = glm::vec2(kWidth, kHeight);
                camera.position = camera.viewport * 0.5f;
                camera.rotation = turned;
                SpriteDraw sprite;
                sprite.position = glm::vec2(80.0f, 60.0f);
                sprite.size = glm::vec2(60.0f);
                sprite.rotation = rotation + turned;
                sprite.flipX = (flips & 1) != 0;
                sprite.flipY = (flips & 2) != 0;
                sprite.normalMap = &normals;
                const auto image = draw(device, renderer, 1.0f, [&] {
                    renderer.setLighting(lighting, camera);
                    renderer.rect({}, renderer.size(), glm::vec4(1.0f));
                    renderer.sprite(&texture, sprite);
                });
                // On the sprite y goes down
                const glm::vec2 flat(sprite.flipX ? -n.x : n.x, sprite.flipY ? n.y : -n.y);
                const float c = std::cos(rotation);
                const float s = std::sin(rotation);
                const glm::vec3 normal(flat.x * c - flat.y * s, flat.x * s + flat.y * c, n.z);
                for (const glm::ivec2& p : {glm::ivec2(80, 60), glm::ivec2(65, 70), glm::ivec2(96, 50)}) {
                    const glm::vec2 world = camera.screenToWorld(glm::vec2(p) + 0.5f);
                    CHECK(pixel(image, std::uint32_t(p.x), std::uint32_t(p.y)).x ==
                          doctest::Approx(lighting.lightAt(world, normal).x).epsilon(0.02));
                }
                // What has no normal map faces the camera
                const glm::vec2 corner = camera.screenToWorld({10.5f, 60.5f});
                CHECK(pixel(image, 10, 60).x == doctest::Approx(lighting.lightAt(corner).x).epsilon(0.02));
            }
}

TEST_CASE("Batch2D: sprites and tiles with their normal maps (#529)") {
    const Texture2D texture;
    const Texture2D normals;
    Batch2D batch;
    SpriteDraw sprite;
    sprite.size = {10.0f, 10.0f};
    batch.sprite(&texture, sprite);
    batch.sprite(&texture, sprite);
    sprite.normalMap = &normals;
    batch.sprite(&texture, sprite);
    batch.rect({}, {5.0f, 5.0f}, glm::vec4(1.0f)); // Goes with any
    batch.setLit(false);
    batch.sprite(&texture, sprite);
    REQUIRE(batch.commands().size() == 2);
    CHECK(batch.commands()[0].normalMap == nullptr);
    CHECK(batch.commands()[1].normalMap == &normals);
    CHECK(batch.commands()[1].vertexCount == 18);
    CHECK(batch.vertices()[0].normal == glm::vec3(1.0f, 0.0f, 1.0f));
    CHECK(batch.vertices()[12].normal == glm::vec3(1.0f, 0.0f, 2.0f));
    CHECK(batch.vertices()[18].normal == glm::vec3(1.0f, 0.0f, 1.0f));
    CHECK(batch.vertices()[24].normal.z == 0.0f);

    // Sorting by layers keeps them
    batch.clear();
    CHECK(batch.lit());
    batch.setLayer(1);
    batch.sprite(&texture, sprite);
    batch.setLayer(0);
    sprite.normalMap = nullptr;
    batch.sprite(&texture, sprite);
    batch.sortLayers();
    REQUIRE(batch.commands().size() == 2);
    CHECK(batch.commands()[0].normalMap == nullptr);
    CHECK(batch.commands()[1].normalMap == &normals);

    Tilemap map({4, 4}, {16, 16});
    Tileset tiles;
    tiles.firstId = 1;
    tiles.tileCount = 4;
    tiles.columns = 2;
    tiles.tileSize = {16, 16};
    tiles.imageSize = {32, 32};
    map.tilesets.push_back(tiles);
    map.fill(map.addLayer("ground"), {0, 0}, {3, 3}, 1);
    const std::vector<const Texture2D*> textures{&texture};
    const std::vector<const Texture2D*> maps{&normals};
    TilemapDrawOptions options;
    options.normalMaps = &maps;
    Camera2D camera;
    camera.position = {32.0f, 32.0f};
    batch.clear();
    CHECK(drawTilemap(batch, map, textures, camera, options) == 16);
    REQUIRE(batch.commands().size() == 1);
    CHECK(batch.commands()[0].normalMap == &normals);
}
