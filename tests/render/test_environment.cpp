// Image-based lighting (#364): EnvironmentMap bakes (sky, equirect, .hdr), the GPU BRDF LUT against the CPU
// reference, and MeshRenderer lit by an environment
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/Environment.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Brdf.h>
#include <mge/procgen/Primitives.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    // One face (layer) and mip of an RGBA16F texture as floats
    std::vector<glm::vec4> downloadHalf(GpuDevice& device, const GpuTexture& texture, std::uint32_t size,
                                        std::uint32_t layer = 0, std::uint32_t mip = 0) {
        const std::vector<std::uint8_t> bytes = device.downloadTexture(texture, size, size, 8, layer, mip);
        std::vector<glm::vec4> texels(std::size_t(size) * size);
        if (bytes.size() != texels.size() * 8) return {};
        for (std::size_t i = 0; i < texels.size(); ++i) {
            std::uint16_t h[4];
            std::memcpy(h, &bytes[i * 8], 8);
            texels[i] = {glm::unpackHalf1x16(h[0]), glm::unpackHalf1x16(h[1]), glm::unpackHalf1x16(h[2]),
                         glm::unpackHalf1x16(h[3])};
        }
        return texels;
    }

    glm::vec3 average(const std::vector<glm::vec4>& texels) {
        glm::vec3 sum(0.0f);
        for (const glm::vec4& t : texels) sum += glm::vec3(t);
        return texels.empty() ? sum : sum / float(texels.size());
    }

    // Lighting with no sun and no hemisphere: everything visible comes from the environment
    Lighting environmentOnly(const EnvironmentMap* env) {
        Lighting lighting;
        lighting.sunColor = glm::vec3(0.0f);
        lighting.skyAmbient = glm::vec3(0.0f);
        lighting.groundAmbient = glm::vec3(0.0f);
        lighting.fog = false;
        lighting.environment = env;
        return lighting;
    }

    float luminance(const std::uint8_t* p) {
        return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
    }

    struct View {
        glm::mat4 viewProjection;
        glm::vec3 eye;
    };

    View lookAt(const glm::vec3& eye, float fovDegrees) {
        return {glm::perspectiveRH_ZO(glm::radians(fovDegrees), 1.0f, 0.1f, 50.0f) *
                    glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0)),
                eye};
    }

    // A late-afternoon sky with a strong, warm sun glow (the environment metals reflect)
    SkySettings testSky() {
        SkySettings sky;
        sky.zenithColor = {0.15f, 0.35f, 0.80f};
        sky.horizonColor = {0.85f, 0.75f, 0.60f};
        sky.groundColor = {0.20f, 0.17f, 0.14f};
        sky.sunDirection = glm::normalize(glm::vec3(0.6f, -0.35f, -0.7f));
        sky.sunColor = {1.0f, 0.85f, 0.6f};
        return sky;
    }
} // namespace

TEST_CASE("Environment: GPU BRDF LUT matches the CPU reference integrateBrdf (#364)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    EnvironmentSettings settings;
    settings.brdfLutSize = 32;
    settings.brdfLutSamples = 256;
    EnvironmentMap env(gpu.device(), settings);
    REQUIRE(env.valid());
    const std::vector<glm::vec4> lut = downloadHalf(gpu.device(), env.brdfLut(), settings.brdfLutSize);
    REQUIRE(lut.size() == 32u * 32u);
    float worst = 0.0f;
    for (std::uint32_t y = 0; y < 32; y += 3)
        for (std::uint32_t x = 0; x < 32; x += 3) {
            const glm::vec2 expected =
                integrateBrdf((float(x) + 0.5f) / 32.0f, (float(y) + 0.5f) / 32.0f, 256);
            const glm::vec4 got = lut[y * 32 + x];
            worst = std::max({worst, std::abs(got.x - expected.x), std::abs(got.y - expected.y)});
        }
    CHECK_MESSAGE(worst < 4e-3f, "largest difference " << worst);
}

TEST_CASE("Environment: a uniform white environment lights white surfaces to white (#364)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    EnvironmentMap env(device);
    REQUIRE(env.valid());
    CHECK_FALSE(env.ready());

    const std::vector<float> white(std::size_t(32) * 16 * 3, 1.0f);
    {
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(env.bakeEquirect(cmd, white.data(), 32, 16));
        REQUIRE(cmd.submitAndWait());
    }
    CHECK(env.ready());

    // Every face of the irradiance and of the roughest specular mip is 1
    const std::uint32_t lastMip = env.settings().specularMips - 1;
    const std::uint32_t lastSize = env.settings().size >> lastMip;
    for (std::uint32_t face = 0; face < 6; ++face) {
        const glm::vec3 irradiance =
            average(downloadHalf(device, env.irradiance(), env.settings().irradianceSize, face));
        const glm::vec3 rough = average(downloadHalf(device, env.specular(), lastSize, face, lastMip));
        for (int c = 0; c < 3; ++c) {
            CHECK(irradiance[c] == doctest::Approx(1.0f).epsilon(0.01));
            CHECK(rough[c] == doctest::Approx(1.0f).epsilon(0.01));
        }
    }

    // A white Lambert sphere and a white rough dielectric render ~white with no other light
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    const GpuMesh sphere = device.uploadMesh(primitives::uvSphere(0.8f, 48, 24, {1.0f, 1.0f, 1.0f, 1.0f}));
    constexpr std::uint32_t kSize = 64;
    const View view = lookAt({0.0f, 0.0f, 3.0f}, 40.0f);
    // A named array, not a braced list: GCC 16 warns of a dangling reference on the list's temporaries.
    const std::array<MeshMaterial, 2> materials{MeshMaterial{}, MeshMaterial::pbr(0.0f, 1.0f)};
    for (const MeshMaterial& material : materials) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setCamera(view.viewProjection, view.eye);
        renderer.setLighting(environmentOnly(&env));
        renderer.draw(sphere, glm::mat4(1.0f), nullptr, MeshPass::Opaque, material);
        renderer.end();
        REQUIRE(cmd.submitAndWait());
        const mge_test::Image image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
        const float centre = luminance(image.pixel(kSize / 2, kSize / 2));
        CHECK_MESSAGE(centre > 240.0f, "PBR " << (material.shading == Shading::Pbr) << ": " << centre);
    }

    // Without the environment the same lighting is black
    GpuTexture target = device.createRenderTarget(kSize, kSize);
    CommandBuffer cmd = device.acquireCommandBuffer();
    REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
    renderer.setCamera(view.viewProjection, view.eye);
    renderer.setLighting(environmentOnly(nullptr));
    renderer.draw(sphere, glm::mat4(1.0f));
    renderer.end();
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image dark{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    CHECK(luminance(dark.pixel(kSize / 2, kSize / 2)) < 2.0f);
}

TEST_CASE("Environment: sky bakes are budgeted and follow the sky (#364)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    EnvironmentSettings settings;
    settings.stepsPerUpdate = 3;
    EnvironmentMap env(device, settings);
    REQUIRE(env.valid());

    // 6 sky faces + mips + irradiance + 5 specular mips = 13 steps: 5 updates of 3
    const SkySettings sky = testSky();
    int updates = 0;
    bool baking = true;
    while (baking && updates < 20) {
        CommandBuffer cmd = device.acquireCommandBuffer();
        baking = env.update(cmd, sky);
        REQUIRE(cmd.submitAndWait());
        ++updates;
        if (baking) CHECK_FALSE(env.ready());
    }
    CHECK(updates == 5);
    CHECK(env.ready());

    // The same sky: nothing to do
    {
        CommandBuffer cmd = device.acquireCommandBuffer();
        CHECK_FALSE(env.update(cmd, sky));
        cmd.submitAndWait();
    }
    CHECK(skyDifference(sky, sky) == 0.0f);

    // Irradiance: blue from above, dim ground colour from below
    const std::uint32_t n = settings.irradianceSize;
    const glm::vec3 up = average(downloadHalf(device, env.irradiance(), n, 2));
    const glm::vec3 down = average(downloadHalf(device, env.irradiance(), n, 3));
    CHECK(up.b > up.r);
    CHECK(up.b > down.b * 1.5f);
    // The mirror mip looking straight up is the zenith colour
    const std::vector<glm::vec4> top = downloadHalf(device, env.specular(), settings.size, 2, 0);
    const glm::vec4 zenith = top[(settings.size / 2) * settings.size + settings.size / 2];
    CHECK(zenith.r == doctest::Approx(sky.zenithColor.r).epsilon(0.05));
    CHECK(zenith.b == doctest::Approx(sky.zenithColor.b).epsilon(0.05));

    // Night falls: a new bake starts, and the previous maps stay in use meanwhile
    SkySettings night = sky;
    night.zenithColor = {0.01f, 0.01f, 0.03f};
    CHECK(skyDifference(sky, night) > settings.changeThreshold);
    CommandBuffer cmd = device.acquireCommandBuffer();
    CHECK(env.update(cmd, night));
    cmd.submitAndWait();
    CHECK(env.ready());
    CHECK(env.baking());
}

TEST_CASE("Environment: loadHdr reads a Radiance .hdr file (#364)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "mge_test_environment.hdr";
    {
        // 4 × 2 flat (non-RLE) RGBE pixels: top row sky blue (0.25, 0.5, 1), bottom row black
        std::ofstream out(path, std::ios::binary);
        out << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 4\n";
        const std::uint8_t sky[4] = {32, 64, 128, 129}, black[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) out.write(reinterpret_cast<const char*>(sky), 4);
        for (int i = 0; i < 4; ++i) out.write(reinterpret_cast<const char*>(black), 4);
    }
    EnvironmentMap env(device);
    REQUIRE(env.valid());
    CommandBuffer cmd = device.acquireCommandBuffer();
    REQUIRE(env.loadHdr(cmd, path));
    REQUIRE(cmd.submitAndWait());
    std::filesystem::remove(path);
    const std::vector<glm::vec4> top = downloadHalf(device, env.environment(), env.settings().size, 2);
    const glm::vec4 zenith = top[(env.settings().size / 2) * env.settings().size + env.settings().size / 2];
    CHECK(zenith.r == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(zenith.g == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(zenith.b == doctest::Approx(1.0f).epsilon(0.02));
    CHECK_FALSE(env.loadHdr(cmd, "does/not/exist.hdr"));
}

TEST_CASE("Render: PBR spheres lit by a baked sky environment (#364)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    EnvironmentMap env(device);
    REQUIRE(env.valid());
    const GpuMesh sphere =
        device.uploadMesh(primitives::uvSphere(0.42f, 48, 24, {0.95f, 0.75f, 0.35f, 1.0f}));
    {
        CommandBuffer cmd = device.acquireCommandBuffer();
        env.bake(cmd, testSky());
        REQUIRE(cmd.submitAndWait());
    }
    REQUIRE(env.ready());

    constexpr std::uint32_t kSize = 192;
    const View view = lookAt({0.0f, 0.0f, 5.0f}, 45.0f);
    auto centre = [](int row, int column) {
        return glm::vec3((float(column) - 1.5f) * 1.0f, (0.5f - float(row)) * 1.0f, 0.0f);
    };
    auto render = [&](const EnvironmentMap* environment) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.05f, 0.05f, 0.06f, 1.0f})) {
            renderer.setCamera(view.viewProjection, view.eye);
            Lighting lighting;
            lighting.sunDirection = testSky().sunDirection;
            lighting.sunColor = glm::vec3(0.8f, 0.7f, 0.55f);
            lighting.fog = false;
            lighting.environment = environment;
            renderer.setLighting(lighting);
            for (int row = 0; row < 2; ++row) // Dielectric, metal
                for (int column = 0; column < 4; ++column)
                    renderer.draw(sphere, glm::translate(glm::mat4(1.0f), centre(row, column)), nullptr,
                                  MeshPass::Opaque,
                                  MeshMaterial::pbr(float(row), 0.05f + 0.3f * float(column)));
            renderer.end();
        }
        cmd.submitAndWait();
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    };
    const mge_test::Image lit = render(&env);
    const mge_test::Image hemisphere = render(nullptr);

    // The polished metal now mirrors the sky above it: its top half picks up the blue zenith
    auto at = [&](const mge_test::Image& image, const glm::vec3& world) {
        const glm::vec4 clip = view.viewProjection * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return image.pixel(std::uint32_t((ndc.x * 0.5f + 0.5f) * kSize),
                           std::uint32_t((0.5f - ndc.y * 0.5f) * kSize));
    };
    const glm::vec3 metalTop = centre(1, 0) + glm::vec3(0.0f, 0.3f, 0.25f);
    const std::uint8_t* reflected = at(lit, metalTop);
    CHECK_MESSAGE(reflected[2] > reflected[0], int(reflected[0])
                                                   << " " << int(reflected[1]) << " " << int(reflected[2]));
    CHECK(std::memcmp(lit.rgba.data(), hemisphere.rgba.data(), lit.rgba.size()) != 0);

    const mge_test::GoldenResult result = mge_test::compareWithGolden("ibl_spheres", lit);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}
