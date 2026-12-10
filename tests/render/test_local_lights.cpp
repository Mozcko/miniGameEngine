// Local point and spot lights (#212) in the mesh shaders
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;

    // A grey floor plane seen from above at an angle, lit only by the given local lights (no sun, dim
    // ambient)
    mge_test::Image renderFloor(GpuDevice& device, MeshRenderer& renderer, const GpuMesh& floor,
                                const std::vector<LocalLight>& lights) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f})) {
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 50.0f);
            const glm::vec3 eye(0.0f, 7.0f, 7.0f);
            renderer.setCamera(proj * glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0)), eye);
            Lighting lighting = Lighting::unlit();
            lighting.sunColor = glm::vec3(0.0f);
            lighting.skyAmbient = glm::vec3(0.05f);
            lighting.groundAmbient = glm::vec3(0.05f);
            renderer.setLighting(lighting);
            renderer.setLocalLights(lights);
            renderer.draw(floor, glm::mat4(1.0f));
            renderer.end();
        }
        cmd.submitAndWait();
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    // Brightness (0-255, red channel) of the pixel where a world point lands
    int pixelAt(const mge_test::Image& image, const glm::vec3& world) {
        const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 50.0f);
        const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 7.0f, 7.0f), glm::vec3(0.0f), glm::vec3(0, 1, 0));
        const glm::vec4 clip = proj * view * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        const int x = int((ndc.x * 0.5f + 0.5f) * float(kSize));
        const int y = int((1.0f - (ndc.y * 0.5f + 0.5f)) * float(kSize)); // Row 0 = top
        return image.rgba[(std::size_t(y) * kSize + std::size_t(x)) * 4];
    }
} // namespace

TEST_CASE("Render: a point light on a plane and a spot cone (#212)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    const GpuMesh floor =
        device.uploadMesh(primitives::plane(12.0f, 12.0f, 24, 24, {0.8f, 0.8f, 0.8f, 1.0f}));
    REQUIRE(floor.boundsRadius > 0.0f);

    const mge_test::Image dark = renderFloor(device, renderer, floor, {});
    CHECK(pixelAt(dark, {0, 0, 0}) < 20);

    // Warm point light 1.5 above the centre, range 4: bright under it, dark beyond the range
    const std::vector<LocalLight> point = {
        LocalLight::point({0.0f, 1.5f, 0.0f}, {1.0f, 0.7f, 0.4f}, 1.5f, 4.0f)};
    const mge_test::Image pointImage = renderFloor(device, renderer, floor, point);
    CHECK(pixelAt(pointImage, {0, 0, 0}) > 150);
    CHECK(pixelAt(pointImage, {2, 0, 0}) < pixelAt(pointImage, {0, 0, 0}));
    CHECK(pixelAt(pointImage, {4.5f, 0, 0}) < 20);
    CHECK(renderer.stats().localLightUploads == 1);
    CHECK(mge_test::compareWithGolden("local_point_light", pointImage).passed);

    // Spot light from above pointing down with a 20°/30° cone: a disc of light with a soft edge
    const std::vector<LocalLight> spot = {LocalLight::spot({0.0f, 4.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
                                                           {0.6f, 0.8f, 1.0f}, 2.0f, 8.0f, 20.0f, 30.0f)};
    const mge_test::Image spotImage = renderFloor(device, renderer, floor, spot);
    CHECK(pixelAt(spotImage, {0, 0, 0}) > 100);
    CHECK(pixelAt(spotImage, {3.5f, 0, 0}) < 20); // tan(30°) × 4 ≈ 2.3: outside the cone
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("local_spot_light", spotImage);
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("Render: a shadowed spot light (flashlight) through the shadow map's spot layer (#212)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 512;
    ShadowMap shadows(device, settings);
    REQUIRE(renderer.valid());
    REQUIRE(shadows.valid());
    const GpuMesh floor =
        device.uploadMesh(primitives::plane(12.0f, 12.0f, 24, 24, {0.8f, 0.8f, 0.8f, 1.0f}));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(0.8f), {0.8f, 0.3f, 0.2f, 1.0f}));
    const glm::mat4 boxModel = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.5f, 0.0f));
    const LocalLight spot = LocalLight::spot({0.0f, 4.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.95f, 0.8f},
                                             2.5f, 9.0f, 30.0f, 40.0f);

    auto renderScene = [&](bool shadowed) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (shadowed) {
            // No sun cascades: only the spot layer
            shadows.render(
                cmd, ShadowCascades{},
                [&](ShadowPass& pass) {
                    CHECK(pass.spot());
                    pass.draw(box, boxModel);
                    pass.draw(floor, glm::mat4(1.0f));
                },
                &spot);
        }
        renderer.setShadows(shadowed ? &shadows : nullptr);
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f})) {
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 50.0f);
            const glm::vec3 eye(0.0f, 7.0f, 7.0f);
            renderer.setCamera(proj * glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0)), eye);
            Lighting lighting = Lighting::unlit();
            lighting.sunColor = glm::vec3(0.0f);
            lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.05f);
            renderer.setLighting(lighting);
            renderer.setLocalLights({spot});
            renderer.draw(floor, glm::mat4(1.0f));
            renderer.draw(box, boxModel);
            renderer.end();
        }
        cmd.submitAndWait();
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    };

    const mge_test::Image unshadowed = renderScene(false);
    const mge_test::Image shadowed = renderScene(true);
    CHECK(shadows.spotLight().has_value());
    CHECK(shadows.lastDrawCalls() == 2);
    // Under the box: lit without the shadow, dark with it; beside the box's shadow both are lit
    CHECK(pixelAt(unshadowed, {0, 0, 0}) > 120);
    CHECK(pixelAt(shadowed, {0, 0, 0}) < 30);
    CHECK(pixelAt(shadowed, {1.6f, 0, 0}) > 80);
    CHECK(std::abs(pixelAt(shadowed, {1.6f, 0, 0}) - pixelAt(unshadowed, {1.6f, 0, 0})) < 8);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("local_spot_shadow", shadowed);
    CHECK_MESSAGE(golden.passed, golden.message);
}
