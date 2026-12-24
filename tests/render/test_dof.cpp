// Depth of field and HDR depth passes in PostProcess (#408): a box in the focal region keeps sharp edges, a
// far box is blurred into the background; an HDR game pass reads the scene depth
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/PostProcess.h>
#include <mge/procgen/Primitives.h>

#include <shaders/post_depth_tint_frag.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;
    constexpr SDL_GPUTextureFormat kOutput = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    float channelDiff(const std::uint8_t* a, const std::uint8_t* b) {
        float d = 0.0f;
        for (int i = 0; i < 3; ++i) d = std::max(d, std::abs(float(a[i]) - float(b[i])));
        return d;
    }
} // namespace

TEST_CASE("Render: depth of field blurs out-of-focus geometry and keeps the focal region sharp (#408)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, PostProcess::kSceneFormat);
    PostProcess post(device, kOutput);
    REQUIRE(renderer.valid());
    REQUIRE(post.valid());
    const GpuMesh nearBox = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.9f, 0.9f, 1.0f}));
    const GpuMesh farBox = device.uploadMesh(primitives::box(glm::vec3(4.0f), {0.9f, 0.9f, 0.9f, 1.0f}));

    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f), glm::vec3(0, 0, -1), glm::vec3(0, 1, 0));
    // In focus: a 1 m box 4 m away, left; out of focus: a 4 m box 20 m away, right (same screen size)
    const glm::mat4 nearModel = glm::translate(glm::mat4(1.0f), glm::vec3(-0.9f, 0.0f, -4.0f));
    const glm::mat4 farModel = glm::translate(glm::mat4(1.0f), glm::vec3(3.6f, 0.0f, -20.0f));
    auto project = [&](const glm::vec3& world) {
        const glm::vec4 clip = projection * view * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return glm::ivec2(int((ndc.x * 0.5f + 0.5f) * kSize), int((0.5f - ndc.y * 0.5f) * kSize));
    };

    auto render = [&](const PostSettings& settings, int passToEnable = -1) {
        post.setSettings(settings);
        for (int i = 0; i < post.passCount(); ++i) post.setPassEnabled(i, i == passToEnable);
        GpuTexture output = device.createRenderTarget(kSize, kSize, kOutput);
        CommandBuffer cmd = device.acquireCommandBuffer();
        SDL_GPUTexture* scene = post.beginScene(kSize, kSize);
        REQUIRE(scene);
        REQUIRE(
            renderer.begin(cmd, scene, post.sceneWidth(), post.sceneHeight(), {0.05f, 0.05f, 0.1f, 1.0f}));
        Lighting lighting;
        lighting.sunColor = glm::vec3(0.0f);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(1.0f);
        lighting.fog = false;
        renderer.setCamera(projection * view, glm::vec3(0.0f));
        renderer.setLighting(lighting);
        renderer.draw(nearBox, nearModel);
        renderer.draw(farBox, farModel);
        renderer.end();
        post.setDepth(renderer.depthTexture(), projection);
        post.apply(cmd, output.get());
        REQUIRE(cmd.submitAndWait());
        return mge_test::Image{kSize, kSize, device.downloadTexture(output, kSize, kSize)};
    };

    PostSettings base;
    base.bloom = false;
    base.antialiasing = Antialiasing::None;
    const mge_test::Image off = render(base);
    CHECK(post.lastPassCount() == 1); // DoF off: no extra pass
    PostSettings dof = base;
    dof.dof = true;
    dof.focalDistance = 4.5f;
    dof.focalRegion = 1.0f;
    dof.focalFalloff = 4.0f;
    dof.maxBlurRadius = 6.0f;
    const mge_test::Image on = render(dof);
    CHECK(post.lastPassCount() == 2);

    // Left edge of the near box (front face at z = -3.5): unchanged on both sides
    const glm::ivec2 nearEdge = project({-1.4f, 0.0f, -3.5f});
    for (int dx : {-3, -2, 2, 3}) {
        const int x = nearEdge.x + dx, y = nearEdge.y;
        CHECK_MESSAGE(channelDiff(on.pixel(x, y), off.pixel(x, y)) < 8.0f, "near edge dx " << dx);
    }
    // Right edge of the far box (front face at z = -18): the box bleeds into the background and the
    // background into the box
    const glm::ivec2 farEdge = project({5.6f, 0.0f, -18.0f});
    const int y = farEdge.y;
    CHECK(channelDiff(on.pixel(farEdge.x + 2, y), off.pixel(farEdge.x + 2, y)) > 20.0f);
    CHECK(channelDiff(on.pixel(farEdge.x - 3, y), off.pixel(farEdge.x - 3, y)) > 10.0f);
    // The middle of each box stays put
    const glm::ivec2 nearMid = project({-0.9f, 0.0f, -3.5f});
    CHECK(channelDiff(on.pixel(nearMid.x, nearMid.y), off.pixel(nearMid.x, nearMid.y)) < 4.0f);

    // Animating the focus allocates nothing new and keeps working
    dof.focalDistance = 20.0f;
    const mge_test::Image refocused = render(dof);
    CHECK(channelDiff(refocused.pixel(farEdge.x + 2, y), off.pixel(farEdge.x + 2, y)) < 8.0f);
    CHECK(channelDiff(refocused.pixel(nearEdge.x + 3, nearEdge.y), off.pixel(nearEdge.x + 3, nearEdge.y)) >
          20.0f);

    // An HDR game pass with depth: everything beyond 10 m (the far box and the background) turns red
    const int tint = post.addPass(shaders::kPostDepthTintFrag, {PostStage::Hdr, true});
    REQUIRE(tint >= 0);
    post.setPassParams(tint, {glm::vec4(10.0f, 0, 0, 0), {}, {}, {}});
    const mge_test::Image tinted = render(base, tint);
    CHECK(post.lastPassCount() == 2);
    const std::uint8_t* farPixel = tinted.pixel(farEdge.x - 6, y);
    CHECK(farPixel[0] > 200);
    CHECK(farPixel[1] < 30);
    const std::uint8_t* nearPixel = tinted.pixel(nearMid.x, nearMid.y);
    CHECK(channelDiff(nearPixel, off.pixel(nearMid.x, nearMid.y)) < 4.0f);

    const mge_test::GoldenResult result = mge_test::compareWithGolden("dof_focus", on);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}
