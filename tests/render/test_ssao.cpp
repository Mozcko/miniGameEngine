// Screen-space ambient occlusion in PostProcess (#366): a box on a plane darkens the floor at the contact,
// open floor and background stay as they were
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/PostProcess.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;
    constexpr SDL_GPUTextureFormat kOutput = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    float luminance(const std::uint8_t* p) {
        return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
    }
} // namespace

TEST_CASE("Render: SSAO darkens the floor where a box meets it (#366)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, PostProcess::kSceneFormat);
    PostProcess post(device, kOutput);
    REQUIRE(renderer.valid());
    REQUIRE(post.valid());
    const GpuMesh floor = device.uploadMesh(primitives::plane(12.0f, 12.0f, 1, 1, {0.7f, 0.7f, 0.7f, 1.0f}));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.8f, 0.5f, 0.3f, 1.0f}));

    const glm::vec3 eye(0.0f, 2.2f, 3.4f);
    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 30.0f);
    const glm::mat4 view = glm::lookAt(eye, glm::vec3(0.0f, 0.3f, 0.0f), glm::vec3(0, 1, 0));
    auto project = [&](const glm::vec3& world) {
        const glm::vec4 clip = projection * view * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return glm::uvec2(std::uint32_t((ndc.x * 0.5f + 0.5f) * kSize),
                          std::uint32_t((0.5f - ndc.y * 0.5f) * kSize));
    };

    auto render = [&](bool ssao) {
        PostSettings settings;
        settings.ssao = ssao;
        settings.ssaoRadius = 0.6f;
        post.setSettings(settings);
        GpuTexture output = device.createRenderTarget(kSize, kSize, kOutput);
        CommandBuffer cmd = device.acquireCommandBuffer();
        SDL_GPUTexture* scene = post.beginScene(kSize, kSize);
        REQUIRE(scene);
        REQUIRE(renderer.begin(cmd, scene, post.sceneWidth(), post.sceneHeight(), {0.4f, 0.6f, 0.9f, 1.0f}));
        Lighting lighting; // Ambient only: the contact darkening is all SSAO's
        lighting.sunColor = glm::vec3(0.0f);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(1.0f);
        lighting.fog = false;
        renderer.setCamera(projection * view, eye);
        renderer.setLighting(lighting);
        renderer.draw(floor, glm::mat4(1.0f));
        renderer.draw(box, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.5f, 0.0f)));
        renderer.end();
        post.setDepth(renderer.depthTexture(), projection);
        post.apply(cmd, output.get());
        REQUIRE(cmd.submitAndWait());
        return mge_test::Image{kSize, kSize, device.downloadTexture(output, kSize, kSize)};
    };
    const mge_test::Image off = render(false);
    const mge_test::Image on = render(true);

    // Floor just in front of the box's base: darker; far floor and the background: unchanged
    const glm::uvec2 contact = project({0.0f, 0.0f, 0.56f});
    const glm::uvec2 open = project({2.2f, 0.0f, 1.6f});
    const glm::uvec2 sky(kSize / 2, 2);
    const float contactOff = luminance(off.pixel(contact.x, contact.y));
    const float contactOn = luminance(on.pixel(contact.x, contact.y));
    CHECK_MESSAGE(contactOn < contactOff * 0.9f, contactOn << " vs " << contactOff);
    CHECK(std::abs(luminance(on.pixel(open.x, open.y)) - luminance(off.pixel(open.x, open.y))) < 6.0f);
    CHECK(std::abs(luminance(on.pixel(sky.x, sky.y)) - luminance(off.pixel(sky.x, sky.y))) < 1.0f);

    // The AO target itself: open background is 1, the contact is occluded
    const glm::uvec2 aoSize = post.ambientOcclusionSize();
    CHECK(aoSize == glm::uvec2(kSize / 2));
    const std::vector<std::uint8_t> ao =
        device.downloadTexture(post.ambientOcclusion(), aoSize.x, aoSize.y, 1);
    REQUIRE(ao.size() == std::size_t(aoSize.x) * aoSize.y);
    CHECK(ao[1 * aoSize.x + aoSize.x / 2] == 255);
    CHECK(ao[(contact.y / 2) * aoSize.x + contact.x / 2] < 200);

    // Without depth the setting does nothing
    post.setDepth(nullptr, projection);
    PostSettings settings;
    settings.ssao = true;
    post.setSettings(settings);
    GpuTexture output = device.createRenderTarget(kSize, kSize, kOutput);
    CommandBuffer cmd = device.acquireCommandBuffer();
    REQUIRE(post.beginScene(kSize, kSize));
    post.apply(cmd, output.get());
    CHECK(post.lastPassCount() == 1);
    cmd.submitAndWait();

    const mge_test::GoldenResult result = mge_test::compareWithGolden("ssao_contact", on);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

// Each pixel of the half-resolution target lies on the corner of four depth texels. Reading now one and now
// another gave the position and the normal of the surface a step, seen as stripes on walls at a slant
TEST_CASE("Render: SSAO leaves a flat wall at a slant even (#637)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, PostProcess::kSceneFormat);
    PostProcess post(device, kOutput);
    REQUIRE(renderer.valid());
    REQUIRE(post.valid());
    const GpuMesh plane = device.uploadMesh(primitives::plane(60.0f, 60.0f, 1, 1, {0.7f, 0.7f, 0.7f, 1.0f}));

    constexpr std::uint32_t kWidth = 640, kHeight = 360;
    PostSettings settings;
    settings.ssao = true;
    settings.ssaoRadius = 0.7f;
    post.setSettings(settings);
    const glm::mat4 projection =
        glm::perspectiveRH_ZO(glm::radians(55.0f), float(kWidth) / float(kHeight), 0.1f, 90.0f);
    // Along a wall that is 1.5 m to the left
    const glm::vec3 eye(0.0f, 1.5f, 0.0f);
    const glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(-0.8f, -0.15f, -1.0f), glm::vec3(0, 1, 0));
    const glm::mat4 wall = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(-1.5f, 0.0f, 0.0f)),
                                       glm::radians(-90.0f), glm::vec3(0, 0, 1));
    GpuTexture output = device.createRenderTarget(kWidth, kHeight, kOutput);
    CommandBuffer cmd = device.acquireCommandBuffer();
    SDL_GPUTexture* scene = post.beginScene(kWidth, kHeight);
    REQUIRE(scene);
    REQUIRE(renderer.begin(cmd, scene, post.sceneWidth(), post.sceneHeight(), {0.0f, 0.0f, 0.0f, 1.0f}));
    renderer.setCamera(projection * view, eye);
    renderer.draw(plane, wall);
    renderer.end();
    post.setDepth(renderer.depthTexture(), projection);
    post.apply(cmd, output.get());
    REQUIRE(cmd.submitAndWait());

    const glm::uvec2 size = post.ambientOcclusionSize();
    const std::vector<std::uint8_t> ao = device.downloadTexture(post.ambientOcclusion(), size.x, size.y, 1);
    REQUIRE(ao.size() == std::size_t(size.x) * size.y);
    int darkest = 255;
    for (std::uint32_t y = 4; y < size.y - 4; ++y)
        for (std::uint32_t x = 4; x < size.x / 2; ++x) darkest = std::min(darkest, int(ao[y * size.x + x]));
    CHECK_MESSAGE(darkest > 245, "darkest: " << darkest);
}
