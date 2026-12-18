// LOD groups and occlusion culling (#367) on the GPU path
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("Render: an object fully hidden behind an occluder issues no draw (#367)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    constexpr std::uint32_t kSize = 96;
    const GpuMesh wall =
        device.uploadMesh(primitives::box(glm::vec3(4.0f, 3.0f, 0.2f), {0.3f, 0.5f, 0.9f, 1.0f}));
    const GpuMesh crate = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.3f, 0.2f, 1.0f}));
    const glm::mat4 wallModel = glm::translate(glm::mat4(1.0f), {0.0f, 1.5f, 0.0f});
    const glm::mat4 hiddenModel = glm::translate(glm::mat4(1.0f), {0.0f, 1.0f, -3.0f});
    const glm::mat4 visibleModel = glm::translate(glm::mat4(1.0f), {3.5f, 1.0f, -3.0f});

    const glm::vec3 eye(0.0f, 1.0f, 6.0f);
    const glm::mat4 viewProj = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 50.0f) *
                               glm::lookAt(eye, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0, 1, 0));
    const auto render = [&](bool cull, std::size_t* removed) {
        RenderQueue queue;
        queue.add({&wall, wallModel, nullptr, MeshPass::Opaque, glm::vec3(wallModel[3]), {}});
        queue.add({&crate, hiddenModel, nullptr, MeshPass::Opaque, glm::vec3(hiddenModel[3]), {}});
        queue.add({&crate, visibleModel, nullptr, MeshPass::Opaque, glm::vec3(visibleModel[3]), {}});
        if (cull) {
            OcclusionBuffer occlusion(128, 128);
            occlusion.begin(viewProj);
            // Conservative occluder: the wall's box, slightly shrunk
            occlusion.addOccluder(Aabb({-1.95f, 0.05f, -0.1f}, {1.95f, 2.95f, 0.1f}));
            occlusion.finish();
            const Frustum frustum = Frustum::fromViewProjection(viewProj);
            *removed = queue.cull(&frustum, &occlusion);
        }
        queue.sort(eye, glm::vec3(0, 0, -1));
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f})) {
            renderer.setCamera(viewProj, eye);
            renderer.setLighting(Lighting::unlit());
            renderer.submit(queue);
            renderer.end();
        }
        cmd.submitAndWait();
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    };

    std::size_t removed = 0;
    const mge_test::Image all = render(false, nullptr);
    CHECK(renderer.stats().totalDrawCalls() == 3);
    const mge_test::Image culled = render(true, &removed);
    CHECK(removed == 1);
    CHECK(renderer.stats().totalDrawCalls() == 2);
    // The hidden crate contributed no pixels: both images are identical
    CHECK(all.rgba == culled.rgba);
}
