// Sun shadows (#211): cascaded shadow map + PCF in the mesh shaders
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/procgen/Primitives.h>
#include <mge/voxel/ChunkMesher.h>
#include <mge/voxel/VoxelWorld.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;
    const float kFov = glm::radians(50.0f);

    struct Scene {
        glm::vec3 eye;
        glm::vec3 target;
        glm::mat4 view() const { return glm::lookAt(eye, target, glm::vec3(0, 1, 0)); }
        glm::mat4 viewProj() const { return glm::perspectiveRH_ZO(kFov, 1.0f, 0.1f, 200.0f) * view(); }
    };

    Lighting sunLight() {
        Lighting l = Lighting::unlit();
        l.sunDirection = glm::normalize(glm::vec3(-0.5f, -1.0f, -0.35f));
        l.sunColor = glm::vec3(0.8f);
        l.skyAmbient = l.groundAmbient = glm::vec3(0.2f);
        return l;
    }

    // Renders casters (with shadows when `shadows` is set) and returns the image
    template <typename Draw>
    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, ShadowMap* shadows, const Scene& scene,
                           const ShadowSettings& settings, Draw&& draw) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        const Lighting lighting = sunLight();
        if (shadows) {
            const ShadowCascades cascades =
                computeShadowCascades(scene.view(), kFov, 1.0f, 0.1f, lighting.sunDirection, settings);
            shadows->render(cmd, cascades, [&](ShadowPass& pass) { draw(&pass); });
        }
        renderer.setShadows(shadows);
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.5f, 0.6f, 0.8f, 1.0f})) {
            renderer.setCamera(scene.viewProj(), scene.eye);
            renderer.setLighting(lighting);
            draw(nullptr);
            renderer.end();
        }
        cmd.submitAndWait();
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    int brightness(const mge_test::Image& image, const Scene& scene, const glm::vec3& world) {
        const glm::vec4 clip = scene.viewProj() * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        const int x = int((ndc.x * 0.5f + 0.5f) * kSize);
        const int y = int((1.0f - (ndc.y * 0.5f + 0.5f)) * kSize);
        const std::uint8_t* p = &image.rgba[(std::size_t(y) * kSize + std::size_t(x)) * 4];
        return (int(p[0]) + int(p[1]) + int(p[2])) / 3;
    }
} // namespace

TEST_CASE("Render: a cube casts a sun shadow onto a plane (#211)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 1024;
    settings.cascadeCount = 2;
    settings.maxDistance = 30.0f;
    ShadowMap shadows(device, settings);
    REQUIRE(renderer.valid());
    REQUIRE(shadows.valid());
    const GpuMesh plane = device.uploadMesh(primitives::plane(12.0f, 12.0f, 1, 1, {0.8f, 0.8f, 0.8f, 1.0f}));
    const GpuMesh cube = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.5f, 0.3f, 1.0f}));
    const Scene scene{{0.0f, 6.0f, 8.0f}, {0.0f, 0.0f, 0.0f}};
    const glm::mat4 cubeModel = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.2f, 0.0f));
    auto draw = [&](ShadowPass* pass) {
        if (pass) {
            pass->draw(plane, glm::mat4(1.0f));
            pass->draw(cube, cubeModel);
        } else {
            renderer.draw(plane, glm::mat4(1.0f));
            renderer.draw(cube, cubeModel);
        }
    };
    const mge_test::Image lit = render(device, renderer, nullptr, scene, settings, draw);
    const mge_test::Image shadowed = render(device, renderer, &shadows, scene, settings, draw);
    CHECK(shadows.lastDrawCalls() == 4); // 2 casters × 2 cascades
    // The ground behind the cube, away from the sun (sun travels −x, −y, −z: the shadow falls towards −x −z)
    const glm::vec3 inShadow(-0.6f, 0.0f, -0.42f);
    const glm::vec3 inSun(3.0f, 0.0f, 3.0f);
    CHECK(brightness(shadowed, scene, inShadow) < brightness(lit, scene, inShadow) - 40);
    CHECK(std::abs(brightness(shadowed, scene, inSun) - brightness(lit, scene, inSun)) <
          4); // No acne in the sun
    // The cube's lit top isn't self-shadowed
    CHECK(std::abs(brightness(shadowed, scene, {0.0f, 1.7f, 0.0f}) -
                   brightness(lit, scene, {0.0f, 1.7f, 0.0f})) < 6);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("shadow_cube_plane", shadowed);
    CHECK_MESSAGE(golden.passed, golden.message);
    // Disabled settings: identical to no shadows
    ShadowSettings off = settings;
    off.enabled = false;
    shadows.setSettings(off);
    const mge_test::Image disabled = render(device, renderer, &shadows, scene, off, draw);
    CHECK(brightness(disabled, scene, inShadow) == brightness(lit, scene, inShadow));
}

TEST_CASE("Render: shadows continue across a cascade transition (#211)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 1024;
    settings.cascadeCount = 3;
    settings.maxDistance = 60.0f;
    ShadowMap shadows(device, settings);
    REQUIRE(shadows.valid());
    const GpuMesh ground = device.uploadMesh(primitives::plane(80.0f, 80.0f, 1, 1, {0.8f, 0.8f, 0.8f, 1.0f}));
    const GpuMesh post = device.uploadMesh(primitives::box({0.6f, 3.0f, 0.6f}, {0.4f, 0.4f, 0.45f, 1.0f}));
    // A row of posts walking away from the camera, through every cascade
    std::vector<glm::mat4> posts;
    for (int i = 0; i < 10; ++i)
        posts.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.5f, -float(i) * 4.0f)));
    const Scene scene{{-7.0f, 5.0f, 8.0f}, {-1.0f, 0.0f, -14.0f}}; // On the side the shadows fall
    auto draw = [&](ShadowPass* pass) {
        if (pass) {
            pass->draw(ground, glm::mat4(1.0f));
            for (const glm::mat4& m : posts)
                if (pass->frustum().intersects(worldBounds(post, m))) pass->draw(post, m);
        } else {
            renderer.draw(ground, glm::mat4(1.0f));
            for (const glm::mat4& m : posts) renderer.draw(post, m);
        }
    };
    const mge_test::Image lit = render(device, renderer, nullptr, scene, settings, draw);
    const mge_test::Image shadowed = render(device, renderer, &shadows, scene, settings, draw);
    // Every post casts a shadow, near and far (different cascades): sample visible ground along each shadow
    const glm::vec3 sun = sunLight().sunDirection;
    const glm::vec3 alongShadow = glm::vec3(sun.x, 0.0f, sun.z) * (3.0f / -sun.y); // Shadow of the post's top
    int shadowedPosts = 0;
    for (int i = 0; i < 6; ++i) {
        const glm::vec3 base = glm::vec3(posts[std::size_t(i)][3]) * glm::vec3(1, 0, 1);
        bool found = false;
        for (float t : {0.5f, 0.65f, 0.8f, 0.95f}) {
            const glm::vec3 spot = base + alongShadow * t;
            if (brightness(lit, scene, spot) < 150) continue; // Hidden behind a post
            found = found || brightness(shadowed, scene, spot) < brightness(lit, scene, spot) - 25;
        }
        if (found) ++shadowedPosts;
    }
    CHECK(shadowedPosts >= 5);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("shadow_cascades_posts", shadowed);
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("Render: voxel chunks cast and receive sun shadows (#211)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 1024;
    settings.cascadeCount = 2;
    settings.maxDistance = 40.0f;
    ShadowMap shadows(device, settings);
    REQUIRE(shadows.valid());

    // A grass floor with a 4-block pillar carrying a 3×3 roof, in one chunk (greedy-meshed, colour-only)
    BlockRegistry registry;
    BlockDesc grass;
    grass.name = "grass";
    grass.color = {0.45f, 0.75f, 0.35f, 1.0f};
    BlockDesc stone;
    stone.name = "stone";
    stone.color = {0.6f, 0.6f, 0.62f, 1.0f};
    const BlockId grassId = registry.add(grass);
    const BlockId stoneId = registry.add(stone);
    VoxelWorld world(registry);
    world.loadChunk({0, 0, 0});
    for (int x = 0; x < kChunkSize; ++x)
        for (int z = 0; z < kChunkSize; ++z) world.setBlock({x, 0, z}, grassId);
    for (int y = 1; y <= 4; ++y) world.setBlock({8, y, 8}, stoneId);
    for (int x = 7; x <= 9; ++x)
        for (int z = 7; z <= 9; ++z) world.setBlock({x, 5, z}, stoneId);
    const ChunkMesh mesh = buildChunkMesh(world, {0, 0, 0});
    const GpuMesh chunk = device.uploadMesh(mesh.opaque);
    REQUIRE_FALSE(chunk.empty());

    const Scene scene{{2.0f, 9.0f, 18.0f}, {7.0f, 1.0f, 6.0f}};
    auto draw = [&](ShadowPass* pass) {
        if (pass)
            pass->draw(chunk, glm::mat4(1.0f));
        else
            renderer.draw(chunk, glm::mat4(1.0f));
    };
    const mge_test::Image lit = render(device, renderer, nullptr, scene, settings, draw);
    const mge_test::Image shadowed = render(device, renderer, &shadows, scene, settings, draw);
    // The roof's shadow on the floor: from the roof centre (8.5, 6, 8.5) along the sun, down to y = 1
    const glm::vec3 sun = sunLight().sunDirection;
    const glm::vec3 roofShadow = glm::vec3(8.5f, 6.0f, 8.5f) + sun * (5.0f / -sun.y);
    CHECK(brightness(shadowed, scene, roofShadow) < brightness(lit, scene, roofShadow) - 30);
    // Open floor in the sun is unchanged (no acne on the greedy-merged top face)
    const glm::vec3 open(12.0f, 1.0f, 13.0f);
    CHECK(std::abs(brightness(shadowed, scene, open) - brightness(lit, scene, open)) < 4);
    // The roof top is lit
    CHECK(std::abs(brightness(shadowed, scene, {8.5f, 6.0f, 9.5f}) -
                   brightness(lit, scene, {8.5f, 6.0f, 9.5f})) < 6);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("shadow_voxel_chunk", shadowed);
    CHECK_MESSAGE(golden.passed, golden.message);
}
