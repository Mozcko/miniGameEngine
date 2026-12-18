// PBR materials in MeshRenderer (#363): metallic-roughness GGX, normal/occlusion/emissive maps, double-sided
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Primitives.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    struct View {
        glm::mat4 viewProjection;
        glm::vec3 eye;
    };

    View lookAt(const glm::vec3& eye, const glm::vec3& target, float fovDegrees = 40.0f) {
        return {glm::perspectiveRH_ZO(glm::radians(fovDegrees), 1.0f, 0.1f, 50.0f) *
                    glm::lookAt(eye, target, glm::vec3(0, 1, 0)),
                eye};
    }

    // Pixel (row 0 = top) where a world point lands
    glm::ivec2 project(const View& view, const glm::vec3& world, std::uint32_t size) {
        const glm::vec4 clip = view.viewProjection * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return {int((ndc.x * 0.5f + 0.5f) * float(size)), int((0.5f - ndc.y * 0.5f) * float(size))};
    }

    const std::uint8_t* pixel(const mge_test::Image& image, glm::ivec2 p) {
        return &image.rgba[(std::size_t(p.y) * image.width + std::size_t(p.x)) * 4];
    }

    float luminance(const std::uint8_t* p) {
        return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
    }

    // Brightest pixel in a square window around a point
    float peak(const mge_test::Image& image, glm::ivec2 c, int radius) {
        float best = 0.0f;
        for (int y = std::max(c.y - radius, 0); y <= std::min(c.y + radius, int(image.height) - 1); ++y)
            for (int x = std::max(c.x - radius, 0); x <= std::min(c.x + radius, int(image.width) - 1); ++x)
                best = std::max(best, luminance(pixel(image, {x, y})));
        return best;
    }

    Lighting studioLighting() {
        Lighting lighting;
        lighting.sunDirection = glm::normalize(glm::vec3(-0.5f, -0.6f, -1.0f));
        lighting.sunColor = glm::vec3(1.0f, 0.97f, 0.92f);
        lighting.skyAmbient = glm::vec3(0.30f, 0.34f, 0.42f);
        lighting.groundAmbient = glm::vec3(0.12f, 0.10f, 0.08f);
        lighting.fog = false;
        return lighting;
    }

    // A tangent-space normal map of horizontal ridges (sine bumps along v), RGBA8
    Texture2D ridgeNormalMap(GpuDevice& device, std::uint32_t size) {
        std::vector<std::uint8_t> rgba(std::size_t(size) * size * 4);
        for (std::uint32_t y = 0; y < size; ++y) {
            const float slope = std::cos(float(y) / float(size) * 6.2831853f * 4.0f) * 0.8f;
            const glm::vec3 n = glm::normalize(glm::vec3(0.0f, slope, 1.0f));
            for (std::uint32_t x = 0; x < size; ++x) {
                std::uint8_t* p = &rgba[(std::size_t(y) * size + x) * 4];
                for (int c = 0; c < 3; ++c) p[c] = std::uint8_t(std::lround((n[c] * 0.5f + 0.5f) * 255.0f));
                p[3] = 255;
            }
        }
        return Texture2D::fromPixels(device, size, size, rgba.data());
    }

    Texture2D solid(GpuDevice& device, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        const std::uint8_t rgba[4] = {r, g, b, 255};
        return Texture2D::fromPixels(device, 1, 1, rgba);
    }
} // namespace

TEST_CASE("Render: PBR sphere grid, metallic rows × roughness columns (#363)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    const GpuMesh sphere =
        device.uploadMesh(primitives::uvSphere(0.42f, 48, 24, {0.85f, 0.32f, 0.18f, 1.0f}));

    constexpr std::uint32_t kSize = 256;
    constexpr int kGrid = 5;
    const View view = lookAt({0.0f, 0.0f, 6.6f}, glm::vec3(0.0f), 50.0f);
    auto centre = [](int row, int column) {
        return glm::vec3((float(column) - 2.0f) * 1.0f, (2.0f - float(row)) * 1.0f, 0.0f);
    };

    GpuTexture target = device.createRenderTarget(kSize, kSize);
    CommandBuffer cmd = device.acquireCommandBuffer();
    REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.05f, 0.05f, 0.06f, 1.0f}));
    renderer.setCamera(view.viewProjection, view.eye);
    renderer.setLighting(studioLighting());
    for (int row = 0; row < kGrid; ++row)
        for (int column = 0; column < kGrid; ++column) {
            const float metallic = float(row) / float(kGrid - 1);
            const float roughness = 0.15f + 0.85f * float(column) / float(kGrid - 1);
            renderer.draw(sphere, glm::translate(glm::mat4(1.0f), centre(row, column)), nullptr,
                          MeshPass::Opaque, MeshMaterial::pbr(metallic, roughness));
        }
    renderer.end();
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};

    // The sun's highlight: sharp and bright on smooth spheres, spread out (dimmer peak) on rough ones
    const int radius = 22;
    for (int row : {0, kGrid - 1}) {
        const float smooth = peak(image, project(view, centre(row, 0), kSize), radius);
        const float rough = peak(image, project(view, centre(row, kGrid - 1), kSize), radius);
        CHECK_MESSAGE(smooth > rough + 30.0f, "row " << row << ": smooth " << smooth << ", rough " << rough);
    }
    // Metals have no diffuse term: a rough metal is much darker than a rough dielectric of the same colour
    const float roughDielectric = luminance(pixel(image, project(view, centre(0, kGrid - 1), kSize)));
    const float roughMetal = luminance(pixel(image, project(view, centre(kGrid - 1, kGrid - 1), kSize)));
    CHECK_MESSAGE(roughMetal < roughDielectric * 0.6f, roughMetal << " vs " << roughDielectric);

    const mge_test::GoldenResult result = mge_test::compareWithGolden("pbr_spheres", image);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

TEST_CASE("Render: normal map, occlusion, emissive and double-sided materials (#363)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());

    const GpuMesh plane = device.uploadMesh(primitives::plane(4.0f, 4.0f, 1, 1, {0.7f, 0.7f, 0.72f, 1.0f}));
    const GpuMesh cube = device.uploadMesh(primitives::box(glm::vec3(0.6f), {0.1f, 0.1f, 0.1f, 1.0f}));
    const Texture2D normals = ridgeNormalMap(device, 64);
    const Texture2D dark = solid(device, 64, 64, 64);
    REQUIRE(normals);
    REQUIRE(dark);

    constexpr std::uint32_t kSize = 160;
    const View view = lookAt({0.0f, 4.0f, 4.0f}, {0.0f, 0.0f, 0.0f});
    Lighting grazing = studioLighting();
    grazing.sunDirection = glm::normalize(glm::vec3(0.0f, -0.35f, 1.0f)); // Low sun across the ridges

    auto render = [&](const MeshMaterial& planeMaterial, const MeshMaterial& cubeMaterial,
                      const Lighting& lighting, const View& camera) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f})) {
            renderer.setCamera(camera.viewProjection, camera.eye);
            renderer.setLighting(lighting);
            renderer.draw(plane, glm::mat4(1.0f), nullptr, MeshPass::Opaque, planeMaterial);
            renderer.draw(cube, glm::translate(glm::mat4(1.0f), {1.2f, 0.3f, 1.0f}), nullptr,
                          MeshPass::Opaque, cubeMaterial);
            renderer.end();
        }
        cmd.submitAndWait();
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    };

    MeshMaterial bumpy = MeshMaterial::pbr(0.0f, 0.55f);
    bumpy.normalTexture = &normals;
    const MeshMaterial glowing = MeshMaterial::pbr(0.0f, 1.0f, {1.0f, 0.5f, 0.0f});
    const mge_test::Image image = render(bumpy, glowing, grazing, view);

    SUBCASE("the normal map shades the ridges") {
        const mge_test::Image flat = render(MeshMaterial::pbr(0.0f, 0.55f), glowing, grazing, view);
        auto spread = [&](const mge_test::Image& img) { // Brightness range along the plane's centre column
            float lo = 255.0f, hi = 0.0f;
            for (float z = -1.5f; z <= 0.5f; z += 0.05f) {
                const float l = luminance(pixel(img, project(view, {-0.5f, 0.0f, z}, kSize)));
                lo = std::min(lo, l);
                hi = std::max(hi, l);
            }
            return hi - lo;
        };
        CHECK(spread(image) > spread(flat) + 40.0f);
    }
    SUBCASE("emissive adds its colour without light") {
        Lighting dark0 = Lighting::unlit();
        dark0.skyAmbient = dark0.groundAmbient = glm::vec3(0.0f);
        const mge_test::Image unlit = render(bumpy, glowing, dark0, view);
        const std::uint8_t* p = pixel(unlit, project(view, {1.2f, 0.6f, 1.0f}, kSize)); // Cube top
        CHECK(int(p[0]) >= 250);
        CHECK(std::abs(int(p[1]) - 128) <= 3);
        CHECK(int(p[2]) <= 3);
        MeshMaterial textured = glowing;
        textured.emissiveTexture = &dark; // Emissive = factor × texture
        const mge_test::Image dimmer = render(bumpy, textured, dark0, view);
        CHECK(std::abs(int(pixel(dimmer, project(view, {1.2f, 0.6f, 1.0f}, kSize))[0]) - 64) <= 3);
    }
    SUBCASE("occlusion darkens ambient light only") {
        Lighting ambientOnly = Lighting::unlit();
        ambientOnly.skyAmbient = glm::vec3(0.8f);
        MeshMaterial occluded = MeshMaterial::pbr(0.0f, 1.0f);
        occluded.occlusionTexture = &dark;
        const glm::ivec2 p = project(view, {-0.5f, 0.0f, 0.0f}, kSize);
        const float open =
            luminance(pixel(render(MeshMaterial::pbr(0.0f, 1.0f), glowing, ambientOnly, view), p));
        const float shaded = luminance(pixel(render(occluded, glowing, ambientOnly, view), p));
        CHECK(shaded == doctest::Approx(open * 64.0f / 255.0f).epsilon(0.08));
        occluded.occlusionStrength = 0.0f;
        CHECK(luminance(pixel(render(occluded, glowing, ambientOnly, view), p)) ==
              doctest::Approx(open).epsilon(0.02));
        // The sun is not occluded
        Lighting sunOnly = grazing;
        sunOnly.skyAmbient = sunOnly.groundAmbient = glm::vec3(0.0f);
        occluded.occlusionStrength = 1.0f;
        CHECK(luminance(pixel(render(occluded, glowing, sunOnly, view), p)) ==
              doctest::Approx(
                  luminance(pixel(render(MeshMaterial::pbr(0.0f, 1.0f), glowing, sunOnly, view), p)))
                  .epsilon(0.02));
    }
    SUBCASE("double-sided planes are drawn and lit from behind") {
        const View below = lookAt({0.0f, -4.0f, 3.0f}, {0.0f, 0.0f, 0.0f});
        Lighting fromBelow = Lighting::unlit();
        fromBelow.skyAmbient = glm::vec3(0.0f);
        fromBelow.groundAmbient = glm::vec3(0.9f); // Lights downward normals: the flipped back face
        const glm::ivec2 p = project(below, {-0.5f, 0.0f, -0.5f}, kSize);
        MeshMaterial material;
        CHECK(luminance(pixel(render(material, glowing, fromBelow, below), p)) == 0.0f); // Culled
        material.doubleSided = true;
        CHECK(luminance(pixel(render(material, glowing, fromBelow, below), p)) > 150.0f);
    }

    SUBCASE("golden") {
        const mge_test::GoldenResult result = mge_test::compareWithGolden("pbr_material_maps", image);
        if (!result.message.empty()) MESSAGE(result.message);
        CHECK(result.passed);
    }
}
