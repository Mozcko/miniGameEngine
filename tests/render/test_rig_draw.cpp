// drawRig2D and Batch2D::triangles (#534)
#include "../gpu/GpuTestContext.h"

#include <doctest/doctest.h>
#include <mge/core/2d/Lighting2D.h>
#include <mge/core/2d/Rig2D.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/RigDraw.h>
#include <mge/graphics/Texture2D.h>

#include <array>
#include <cmath>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 96;

    std::vector<std::uint8_t> draw(GpuDevice& device, Renderer2D& renderer,
                                   const std::function<void()>& add) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        {
            ColorTarget clear;
            clear.texture = target.get();
            clear.clearColor = {0.0f, 0.0f, 0.0f, 1.0f};
            RenderPass pass = cmd.beginRenderPass(clear);
        }
        renderer.begin(kSize, kSize);
        add();
        renderer.flush(cmd, target.get());
        REQUIRE(cmd.submitAndWait());
        return device.downloadTexture(target, kSize, kSize);
    }

    glm::ivec3 pixel(const std::vector<std::uint8_t>& image, int x, int y) {
        const std::uint8_t* p = &image[(std::size_t(y) * kSize + std::size_t(x)) * 4];
        return {p[0], p[1], p[2]};
    }

    // Four squares of 8 x 8: red, green above; blue, white below
    Texture2D fourColors(GpuDevice& device) {
        std::vector<std::uint8_t> pixels;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) {
                const bool right = x >= 8;
                const bool below = y >= 8;
                const std::array<std::uint8_t, 3> color =
                    below ? (right ? std::array<std::uint8_t, 3>{255, 255, 255}
                                   : std::array<std::uint8_t, 3>{0, 0, 255})
                          : (right ? std::array<std::uint8_t, 3>{0, 255, 0}
                                   : std::array<std::uint8_t, 3>{255, 0, 0});
                pixels.insert(pixels.end(), {color[0], color[1], color[2], 255});
            }
        return Texture2D::fromPixels(device, 16, 16, pixels.data());
    }

    // A body and, on it, an arm to the right
    std::shared_ptr<const Rig2D> makeRig() {
        auto rig = std::make_shared<Rig2D>();
        Joint body;
        body.name = "body";
        Joint arm;
        arm.name = "arm";
        arm.parent = 0;
        arm.rest.position = {8.0f, 0.0f, 0.0f};
        rig->skeleton = Skeleton({body, arm});
        rig->lengths = {0.0f, 20.0f};
        rig->pieces = {RigPiece2D::image("body", {16.0f, 16.0f}, {0.0f, 0.0f}, {1.0f, 1.0f}),
                       RigPiece2D::image("arm", {20.0f, 6.0f}, {0.5f, 0.0f}, {1.0f, 0.5f}, {0.0f, 0.5f})};
        rig->slots = {{"body", 0, glm::vec4(1.0f), 0}, {"arm", 1, {1.0f, 1.0f, 0.0f, 1.0f}, 0}};
        rig->skins = {{"default", {{0}, {1}}}};
        REQUIRE(rig->finish());
        return rig;
    }
} // namespace

TEST_CASE("RigDraw: triangles go in the batch of the sprites (#534)") {
    Batch2D batch;
    const glm::vec2 points[5] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}, {20, 5}};
    const glm::vec2 uvs[5] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}, {1, 0.5f}};
    const std::uint16_t indices[9] = {0, 1, 2, 0, 2, 3, 1, 4, 2};
    TrianglesDraw mesh;
    mesh.points = points;
    mesh.uvs = uvs;
    mesh.indices = indices;
    mesh.indexCount = 9;
    const Texture2D* texture = reinterpret_cast<const Texture2D*>(&batch); // Only compared
    SpriteDraw sprite;
    sprite.size = {4.0f, 4.0f};
    batch.sprite(texture, sprite);
    batch.setLayer(-1);
    batch.triangles(texture, mesh);
    CHECK(batch.commands().size() == 1);
    // Three triangles are two primitives of six vertices: the last triangle has no area
    REQUIRE(batch.vertices().size() == 18);
    CHECK(batch.vertices()[15].position == batch.vertices()[16].position);
    CHECK(batch.vertices()[13].position == glm::vec3(20.0f, 5.0f, 0.0f));
    batch.sortLayers();
    CHECK(batch.vertices()[0].position == glm::vec3(0.0f));
    CHECK(batch.commands().size() == 1);

    // Which way the picture goes, for normal maps: turned a quarter, and seen in a mirror
    batch.clear();
    mesh.normalMap = texture;
    mesh.indexCount = 6;
    batch.triangles(texture, mesh);
    CHECK(batch.vertices()[0].normal == glm::vec3(1.0f, 0.0f, 2.0f));
    CHECK(batch.vertices()[3].normal == glm::vec3(1.0f, 0.0f, 2.0f));
    const glm::vec2 turned[4] = {{10, 0}, {10, 10}, {0, 10}, {0, 0}};
    mesh.points = turned;
    batch.triangles(texture, mesh);
    CHECK(batch.vertices()[6].normal == glm::vec3(0.0f, 1.0f, 2.0f));
    const glm::vec2 mirrored[4] = {{10, 0}, {0, 0}, {0, 10}, {10, 10}};
    mesh.points = mirrored;
    batch.triangles(texture, mesh);
    CHECK(batch.vertices()[12].normal == glm::vec3(-1.0f, 0.0f, -2.0f));

    batch.clear();
    batch.pushClip({{0.0f, 0.0f}, {0.0f, 0.0f}});
    batch.triangles(texture, mesh);
    CHECK(batch.vertices().empty());
}

TEST_CASE("RigDraw: a character where it is told to be (#534)") {
    GpuTestContext ctx;
    if (!ctx.available()) return;
    Renderer2D renderer(ctx.device(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    const Texture2D texture = fourColors(ctx.device());
    RigPlayer2D player(makeRig());
    RigDraw where;
    where.position = {40.0f, 40.0f};
    where.scale = {2.0f, 2.0f};
    where.nearest = true;
    std::vector<std::uint8_t> image = draw(ctx.device(), renderer, [&] {
        drawRig2D(renderer, &texture, player, where);
        CHECK(renderer.commands().size() == 1);
    });
    // The picture as it is, twice as big...
    CHECK(pixel(image, 30, 30) == glm::ivec3(255, 0, 0));
    CHECK(pixel(image, 50, 30) == glm::ivec3(0, 255, 0));
    CHECK(pixel(image, 30, 50) == glm::ivec3(0, 0, 255));
    CHECK(pixel(image, 50, 50) == glm::ivec3(255, 255, 255));
    // ...and the arm in front, its white made yellow, from x = 56 to 96
    CHECK(pixel(image, 75, 40) == glm::ivec3(255, 255, 0));
    CHECK(pixel(image, 75, 50) == glm::ivec3(0, 0, 0));

    // Mirrored, with the arm down
    RigGoal2D down;
    down.target = {8.0f, 100.0f};
    player.setGoal("arm", down);
    player.update(0.0f);
    where.scale = {-2.0f, 2.0f};
    where.tint = {1.0f, 1.0f, 1.0f, 0.5f};
    image = draw(ctx.device(), renderer, [&] { drawRig2D(renderer, &texture, player, where); });
    CHECK(std::abs(pixel(image, 30, 30).g - 128) <= 1);
    CHECK(std::abs(pixel(image, 50, 30).r - 128) <= 1);
    CHECK(std::abs(pixel(image, 24, 70).r - 128) <= 1);
    CHECK(pixel(image, 75, 40) == glm::ivec3(0, 0, 0));
}
