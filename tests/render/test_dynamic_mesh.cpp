// Meshes that change every frame (#512)
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/DynamicMesh.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("DynamicMesh: draws what it was last given, larger or smaller (#512)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    constexpr std::uint32_t kSize = 64;
    const glm::vec3 eye(1.0f, 1.5f, 3.0f);
    const glm::mat4 viewProj = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 50.0f) *
                               glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    const auto draw = [&](const GpuMesh& mesh, const GpuTexture& target) {
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setCamera(viewProj, eye);
        renderer.draw(mesh, glm::mat4(1.0f));
        renderer.end();
        return cmd;
    };
    const auto pixels = [&](const GpuMesh& mesh) {
        const GpuTexture target = device.createRenderTarget(kSize, kSize);
        draw(mesh, target).submitAndWait();
        return device.downloadTexture(target, kSize, kSize);
    };

    const MeshData shapes[] = {primitives::box(glm::vec3(1.0f), {0.9f, 0.3f, 0.2f, 1.0f}),
                               primitives::icosphere(0.8f, 3, {0.2f, 0.8f, 0.3f, 1.0f}),
                               primitives::box(glm::vec3(0.5f, 1.5f, 0.3f), {0.3f, 0.5f, 0.9f, 1.0f})};
    DynamicMesh dynamic;
    CHECK(dynamic.mesh().empty());
    for (const MeshData& shape : shapes) {
        const GpuMesh fixed = device.uploadMesh(shape);
        REQUIRE(dynamic.update(device, shape));
        CHECK(dynamic.mesh().indexCount == fixed.indexCount);
        CHECK(dynamic.mesh().boundsCenter == fixed.boundsCenter);
        CHECK(dynamic.mesh().boundsRadius == doctest::Approx(fixed.boundsRadius));
        CHECK(pixels(dynamic.mesh()) == pixels(fixed));
    }

    // Frames that are still to be drawn keep the shape that they were given
    const GpuMesh first = device.uploadMesh(shapes[0]);
    REQUIRE(dynamic.update(device, shapes[0]));
    const GpuTexture target = device.createRenderTarget(kSize, kSize);
    CommandBuffer cmd = draw(dynamic.mesh(), target);
    REQUIRE(cmd.submit());
    REQUIRE(dynamic.update(device, shapes[2]));
    REQUIRE(dynamic.update(device, shapes[1]));
    CHECK(device.downloadTexture(target, kSize, kSize) == pixels(first));

    // Nothing, and then something again
    CHECK(dynamic.update(device, MeshData{}));
    CHECK(dynamic.mesh().empty());
    CHECK(pixels(dynamic.mesh()) == pixels(GpuMesh{}));
    CHECK(dynamic.update(device, shapes[0]));
    CHECK(pixels(dynamic.mesh()) == pixels(first));

    // Without all the attributes there is nothing to upload
    MeshData bare;
    bare.positions = shapes[0].positions;
    bare.indices = shapes[0].indices;
    CHECK_FALSE(dynamic.update(device, bare));
    CHECK(dynamic.mesh().empty());
    CHECK(device.uploadMesh(bare).empty());
}
