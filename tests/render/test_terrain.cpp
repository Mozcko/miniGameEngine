// Terrain (#525): levels of detail, materials, edits and shadows
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/math/ShadowCascades.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/Terrain.h>
#include <mge/procgen/Noise.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 200;
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    struct View {
        glm::mat4 camera{1.0f};
        glm::vec3 eye{0.0f};
        Lighting lighting = Lighting::unlit();
        const ShadowMap* shadows = nullptr;
    };
    // Straight down on a square around a point; +x is right, and +z is down in the picture
    View above(const glm::vec2& center, float half, float height = 200.0f) {
        View view;
        view.eye = {center.x, height, center.y};
        view.camera = glm::orthoRH_ZO(-half, half, -half, half, 0.1f, 2.0f * height) *
                      glm::lookAt(view.eye, glm::vec3(center.x, 0.0f, center.y), glm::vec3(0, 0, -1));
        return view;
    }
    View perspective(const glm::vec3& eye, const glm::vec3& target) {
        View view;
        view.eye = eye;
        view.camera = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 3000.0f) *
                      glm::lookAt(eye, target, glm::vec3(0, 1, 0));
        return view;
    }

    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, const View& view,
                           const std::function<void()>& draw, const glm::vec4& sky = {1, 0, 1, 1}) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, sky));
        renderer.setCamera(view.camera, view.eye);
        renderer.setLighting(view.lighting);
        renderer.setShadows(view.shadows);
        draw();
        renderer.end();
        cmd.submitAndWait();
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    glm::ivec3 at(const mge_test::Image& image, float u, float v) { // From the top left
        const std::uint8_t* p =
            image.pixel(std::uint32_t(u * float(kSize - 1)), std::uint32_t(v * float(kSize - 1)));
        return {p[0], p[1], p[2]};
    }
    bool close(const glm::ivec3& a, const glm::ivec3& b, int tolerance = 3) {
        const glm::ivec3 d = glm::abs(a - b);
        return std::max({d.x, d.y, d.z}) <= tolerance;
    }

    Lighting sun(const glm::vec3& direction) { // Travels there
        Lighting lighting;
        lighting.sunDirection = glm::normalize(direction);
        lighting.fog = false;
        return lighting;
    }

    std::shared_ptr<Heightfield> hills(const glm::ivec2& samples, float height, float spacing = 1.0f) {
        const glm::vec2 half = glm::vec2(samples - 1) * spacing * 0.5f;
        auto field = std::make_shared<Heightfield>(samples, spacing, glm::vec3(-half.x, 0.0f, -half.y));
        const Noise noise(7);
        field->generate([&](float x, float z) { return height * noise.fbm(NoiseType::Simplex, x * 0.012f, z * 0.012f); });
        return field;
    }

    // All triangles, as an ordinary mesh
    MeshData meshOf(const Heightfield& field) {
        MeshData mesh;
        for (int z = 0; z < field.size().y; ++z) {
            for (int x = 0; x < field.size().x; ++x) {
                const glm::vec3 p = field.position(x, z);
                mesh.positions.push_back(p);
                mesh.normals.push_back(field.normal(p.x, p.z));
                mesh.colors.push_back(glm::vec4(1.0f));
                mesh.uvs.push_back(glm::vec2(0.0f));
            }
        }
        const auto row = std::uint32_t(field.size().x);
        for (std::uint32_t z = 0; z + 1 < std::uint32_t(field.size().y); ++z)
            for (std::uint32_t x = 0; x + 1 < row; ++x) {
                const std::uint32_t a = z * row + x;
                mesh.indices.insert(mesh.indices.end(), {a, a + row, a + 1, a + 1, a + row, a + row + 1});
            }
        return mesh;
    }

    int differing(const mge_test::Image& a, const mge_test::Image& b, int tolerance) {
        int count = 0;
        for (std::uint32_t y = 0; y < kSize; ++y)
            for (std::uint32_t x = 0; x < kSize; ++x) {
                const std::uint8_t *p = a.pixel(x, y), *q = b.pixel(x, y);
                count += close({p[0], p[1], p[2]}, {q[0], q[1], q[2]}, tolerance) ? 0 : 1;
            }
        return count;
    }
} // namespace

TEST_CASE("Render: a terrain looks like the mesh of all its triangles (#525)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    Terrain terrain(device);
    REQUIRE(terrain.valid());
    CHECK(!terrain.update()); // Nothing yet
    const auto field = hills({385, 301}, 30.0f);
    terrain.setHeightfield(field);
    REQUIRE(terrain.update());
    const GpuMesh mesh = device.uploadMesh(meshOf(*field));

    View view = perspective({-20.0f, 28.0f, 90.0f}, {20.0f, 0.0f, 0.0f});
    view.lighting = sun({-0.4f, -1.0f, -0.3f});
    const mge_test::Image expected =
        render(device, renderer, view, [&] { renderer.draw(mesh, glm::mat4(1.0f)); });
    const mge_test::Image image = render(device, renderer, view, [&] { CHECK(renderer.draw(terrain)); });
    CHECK(renderer.stats().drawCalls[0] == 1);
    CHECK(renderer.stats().triangles[0] > 10000);
    CHECK(renderer.stats().triangles[0] < 2 * 384 * 300);
    CHECK(differing(expected, image, 8) < int(kSize * kSize) / 20); // Less detail in the distance
    TerrainSettings settings;
    settings.detail = 1000.0f;
    terrain.setSettings(settings);
    const mge_test::Image all = render(device, renderer, view, [&] { renderer.draw(terrain); });
    CHECK(differing(expected, all, 16) < int(kSize * kSize) / 100); // Steep parts blend their normals differently
    terrain.setSettings({});

    // No holes from anywhere: the magenta sky never shows through
    for (const float height : {5.0f, 60.0f, 300.0f, 1200.0f}) {
        const View down = above({0.0f, 0.0f}, 140.0f, height + 40.0f);
        const mge_test::Image top = render(device, renderer, down, [&] { renderer.draw(terrain); });
        int holes = 0;
        for (std::uint32_t y = 0; y < kSize; ++y)
            for (std::uint32_t x = 0; x < kSize; ++x)
                holes += top.pixel(x, y)[1] < 128 ? 1 : 0;
        CHECK(holes == 0);
    }
}

TEST_CASE("Render: the materials of a terrain are where the splat map says, and follow edits (#525)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    Terrain terrain(device, [] {
        TerrainSettings settings;
        settings.textureSize = 32;
        return settings;
    }());
    auto field = std::make_shared<Heightfield>(glm::ivec2(65, 65), 1.0f, glm::vec3(100.0f, 0.0f, 200.0f));
    auto splat = std::make_shared<SplatMap>(SplatMap::over(*field));
    terrain.setHeightfield(field);
    terrain.setSplatMap(splat);
    CHECK(!terrain.setLayer(8, {}));
    TerrainLayer layer;
    const glm::vec3 colors[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {0.5f, 0.5f, 0.5f}};
    for (int i = 0; i < 6; ++i) {
        layer.color = colors[i];
        REQUIRE(terrain.setLayer(i, layer));
    }
    // The 65 samples fill the picture: a texel is about 3 pixels
    const View view = above({132.0f, 232.0f}, 32.0f);
    const auto shoot = [&] {
        REQUIRE(terrain.update());
        return render(device, renderer, view, [&] { renderer.draw(terrain); });
    };
    mge_test::Image image = shoot();
    CHECK(close(at(image, 0.5f, 0.5f), {255, 0, 0}));

    splat->paint({116.0f, 216.0f}, 8.0f, 1);
    splat->paint({148.0f, 216.0f}, 8.0f, 2);
    splat->paint({116.0f, 248.0f}, 8.0f, 4);
    image = shoot();
    CHECK(close(at(image, 0.25f, 0.25f), {0, 255, 0}));
    CHECK(close(at(image, 0.75f, 0.25f), {0, 0, 255}));
    CHECK(close(at(image, 0.25f, 0.75f), {0, 255, 255}));
    CHECK(close(at(image, 0.75f, 0.75f), {255, 0, 0}));

    SUBCASE("a texture is the right way up, seen from above") {
        const glm::u8vec4 texels[4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
        const Texture2D corners = Texture2D::fromPixels(device, 2, 2, &texels[0].r); // The top row first
        TerrainLayer picture;
        picture.albedo = &corners;
        picture.tileSize = 64.0f; // Once
        REQUIRE(terrain.setLayer(0, picture));
        splat->fill(0);
        image = shoot();
        CHECK(close(at(image, 0.25f, 0.25f), {255, 0, 0}, 40));
        CHECK(close(at(image, 0.75f, 0.25f), {0, 255, 0}, 40));
        CHECK(close(at(image, 0.25f, 0.75f), {0, 0, 255}, 40));
        CHECK(close(at(image, 0.75f, 0.75f), {255, 255, 255}, 40));
    }
    SUBCASE("the ground follows its edits, and its normals too") {
        View lit = view;
        lit.lighting = sun({-1.0f, -1.0f, 0.0f}); // From +x
        lit.lighting.sunColor = glm::vec3(0.4f);
        const auto shootLit = [&] {
            REQUIRE(terrain.update());
            return render(device, renderer, lit, [&] { renderer.draw(terrain); });
        };
        const mge_test::Image flat = shootLit();
        field->raise({148.0f, 248.0f}, 8.0f, 6.0f);
        const mge_test::Image hill = shootLit();
        CHECK(at(hill, 0.82f, 0.75f).x > at(flat, 0.82f, 0.75f).x + 10); // Towards the sun
        CHECK(at(hill, 0.68f, 0.75f).x < at(flat, 0.68f, 0.75f).x - 10);
        CHECK(at(hill, 0.5f, 0.5f) == at(flat, 0.5f, 0.5f));
        // The same as if all of it were new
        Terrain fresh(device, terrain.settings());
        for (int i = 0; i < 6; ++i) {
            layer.color = colors[i];
            fresh.setLayer(i, layer);
        }
        fresh.setHeightfield(field);
        fresh.setSplatMap(splat);
        REQUIRE(fresh.update());
        const mge_test::Image again = render(device, renderer, lit, [&] { renderer.draw(fresh); });
        CHECK(differing(hill, again, 1) == 0);
    }
    SUBCASE("another place: what is drawn goes along") {
        field->setOrigin({-32.0f, 0.0f, -32.0f});
        splat->setOrigin({-32.0f, -32.0f});
        REQUIRE(terrain.update());
        const mge_test::Image moved =
            render(device, renderer, above({0.0f, 0.0f}, 32.0f), [&] { renderer.draw(terrain); });
        CHECK(differing(image, moved, 2) == 0);
    }
}

TEST_CASE("Render: a hill casts its shadow on the terrain behind it (#525)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    Terrain terrain(device);
    auto field = std::make_shared<Heightfield>(glm::ivec2(129, 129), 1.0f, glm::vec3(-64.0f, 0.0f, -64.0f));
    field->raise({0.0f, 0.0f}, 12.0f, 14.0f);
    terrain.setHeightfield(field);
    REQUIRE(terrain.update());

    View view = perspective({0.0f, 60.0f, 60.0f}, {0.0f, 0.0f, 0.0f});
    view.lighting = sun({1.0f, -0.5f, 0.0f}); // From −x, low
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 1024;
    settings.maxDistance = 200.0f;
    ShadowMap shadows(device, settings);
    REQUIRE(shadows.valid());
    const glm::mat4 look = glm::lookAt(view.eye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    const ShadowCascades cascades = computeShadowCascades(look, glm::radians(60.0f), 1.0f, 0.1f,
                                                          view.lighting.sunDirection, settings);
    CommandBuffer cmd = device.acquireCommandBuffer();
    shadows.render(cmd, cascades, [&](ShadowPass& pass) { CHECK(pass.draw(terrain, view.eye)); });
    cmd.submitAndWait();
    CHECK(shadows.lastDrawCalls() > 0);

    const mge_test::Image without = render(device, renderer, view, [&] { renderer.draw(terrain); });
    view.shadows = &shadows;
    const mge_test::Image with = render(device, renderer, view, [&] { renderer.draw(terrain); });
    const auto pixel = [&](const glm::vec3& p) {
        const glm::vec4 clip = view.camera * glm::vec4(p, 1.0f);
        return glm::vec2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
    };
    const glm::vec2 behind = pixel({18.0f, 0.0f, 0.0f});
    const glm::vec2 before = pixel({-20.0f, 0.0f, 0.0f});
    CHECK(at(with, behind.x, behind.y).x < at(without, behind.x, behind.y).x - 20);
    CHECK(close(at(with, before.x, before.y), at(without, before.x, before.y)));
    CHECK(differing(with, without, 6) < int(kSize * kSize) / 6); // The rest doesn't shadow itself
}

TEST_CASE("Render: hills with grass, rock and snow (#525)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    TerrainSettings settings;
    settings.textureSize = 64;
    settings.shading = Shading::Pbr;
    settings.variation = 0.15f;
    Terrain terrain(device, settings);
    const auto field = hills({513, 513}, 40.0f);
    auto splat = std::make_shared<SplatMap>(SplatMap::over(*field, 2));
    SplatRule rock, snow;
    rock.layer = 1;
    rock.minSlope = 32.0f;
    snow.layer = 2;
    snow.minHeight = 9.0f;
    snow.maxSlope = 34.0f;
    splat->apply(*field, {rock, snow});
    std::vector<glm::u8vec4> checks(64 * 64);
    for (std::size_t i = 0; i < checks.size(); ++i)
        checks[i] = glm::u8vec4(glm::u8vec3((i / 8 + i / 512) % 2 == 0 ? 255 : 200), 255);
    const Texture2D checker = Texture2D::fromPixels(device, 64, 64, &checks[0].r);
    TerrainLayer grass, stone, white;
    grass.color = {0.25f, 0.45f, 0.15f};
    stone.color = {0.45f, 0.4f, 0.36f};
    stone.albedo = &checker;
    stone.tileSize = 10.0f;
    stone.triplanar = true;
    stone.roughness = 0.8f;
    white.color = {0.92f, 0.94f, 1.0f};
    white.roughness = 0.6f;
    REQUIRE(terrain.setLayer(0, grass));
    REQUIRE(terrain.setLayer(1, stone));
    REQUIRE(terrain.setLayer(2, white));
    terrain.setHeightfield(field);
    terrain.setSplatMap(splat);
    REQUIRE(terrain.update());
    View view = perspective({-60.0f, 52.0f, 170.0f}, {10.0f, 0.0f, 0.0f});
    view.lighting = sun({-0.6f, -0.6f, -0.3f});
    view.lighting.fog = true;
    view.lighting.fogColor = {0.55f, 0.7f, 0.9f};
    view.lighting.fogStart = 150.0f;
    view.lighting.fogEnd = 700.0f;
    const mge_test::Image image =
        render(device, renderer, view, [&] { renderer.draw(terrain); }, {0.55f, 0.7f, 0.9f, 1.0f});
    const auto result = mge_test::compareWithGolden("terrain_hills", image);
    CHECK_MESSAGE(result.passed, result.message);
}
